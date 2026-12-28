"""python tests/check_equipment.py AssetExporter.exe ../client"""
from pathlib import Path
import json
import shutil
import struct
import subprocess
import sys
import tempfile


def run(*args, fails=False):
    result = subprocess.run([sys.argv[1], *args], capture_output=True, timeout=120)
    assert (result.returncode != 0) == fails, (args, result.stderr)
    return result.stderr


def read(path):
    data = path.read_bytes()
    size = struct.unpack_from("<I", data, 12)[0]
    return json.loads(data[20:20+size]), data[28+size:]


def positions(doc, binary, mesh):
    for primitive in doc["meshes"][mesh]["primitives"]:
        attributes = primitive["attributes"]
        assert "JOINTS_0" not in attributes and "WEIGHTS_0" not in attributes
        accessor = doc["accessors"][attributes["POSITION"]]
        view = doc["bufferViews"][accessor["bufferView"]]
        start = view.get("byteOffset", 0) + accessor.get("byteOffset", 0)
        yield binary[start:start + accessor["count"] * 12]


def attachment(doc, slot, socket):
    nodes = doc["nodes"]
    i, = [i for i, n in enumerate(nodes) if n["name"].startswith(slot + "_")]
    parent, = [p for p, n in enumerate(nodes) if i in n.get("children", [])]
    assert nodes[parent]["name"] == socket and parent in doc["skins"][0]["joints"]
    assert "skin" not in nodes[i] and i not in doc["scenes"][0]["nodes"]
    return nodes[i]["mesh"]


with tempfile.TemporaryDirectory() as tmp:
    out = Path(tmp)
    client = Path(sys.argv[2])
    src = client / "char/tmABCD"
    items = client / "image/Sinimage/Items/DropItem"
    hero = out / "hero.glb"
    args = ["--input", src / "B022.inx", "--output", hero]
    run("--input", src / "E015.inx", "--head", "tfh-e01c.inx", "--weapon", "WD120",
        "--offhand", "WD120", "--clips", "49,26,37,73,74", "--output", hero)
    assassin, _ = read(hero)
    assert len(assassin["animations"]) == 5
    modes = []
    for mesh in assassin["meshes"]:
        for primitive in mesh["primitives"]:
            mat = assassin["materials"][primitive["material"]]
            mode = mat.get("alphaMode", "OPAQUE")
            modes.append((mat["name"].lower(), mode))
            if mode == "MASK":
                assert abs(mat["alphaCutoff"] - 60/255) < 1e-6
    assert sorted(modes) == sorted([
        ("tbhe15", "MASK"), ("tahe15", "OPAQUE"), ("tlhe15", "OPAQUE"), ("tshe15", "OPAQUE"),
        ("tfhe01c", "OPAQUE"), ("tfhe01", "MASK"), ("tfhe", "OPAQUE"),
        ("itwd120_1", "OPAQUE"), ("itwd120_1", "OPAQUE"),
    ])
    run("--item", items / "itWD120.smd", "--output", out / "single.glb")
    dagger, _ = read(out / "single.glb")
    assert dagger["materials"][0].get("alphaMode", "OPAQUE") == "OPAQUE"

    run(*args, "--head", "Tmh-b04d.inx", "--weapon", "WA114", "--shield", "DS123",
        "--clips", "38,17,27,50,52")
    doc, binary = read(hero)
    assert len(doc["skins"]) == 1 and len(doc["meshes"]) == 4
    assert len([n for n in doc["nodes"] if n.get("skin") == 0]) == 2
    assert [a["extras"]["inxEntry"] for a in doc["animations"]] == [38, 17, 27, 50, 52]
    for slot, socket, code in [("weapon", "Bip weapon01", "WA114"), ("shield", "Bip01 L Forearm", "DS123")]:
        mesh = attachment(doc, slot, socket)
        run("--item", code, "--item-dir", items, "--output", out / "single.glb")
        single, buf = read(out / "single.glb")
        assert not single.get("skins") and single["images"]
        assert list(positions(single, buf, 0)) == list(positions(doc, binary, mesh))
        for p in doc["meshes"][mesh]["primitives"]:
            mat = doc["materials"][p["material"]]
            tex = mat["pbrMetallicRoughness"]["baseColorTexture"]["index"]
            assert doc["images"][doc["textures"][tex]["source"]]["bufferView"] >= 0

    # WS101 has a non-identity object transform. The attached mesh must retain
    # the exact SMD local coordinates instead of applying that transform twice.
    run("--items", "--input-path", items, "--output-path", out, "--prefix", "itWS101")
    assert len(list(out.glob("it*.glb"))) == 1
    single, buf = read(out / "itWS101.glb")
    raw = (items / "itWS101.smd").read_bytes()
    obj = struct.unpack_from("<I", raw, 36)[0]
    vertices = struct.unpack_from("<I", raw, obj + 84)[0]
    expected = set()
    for i in range(vertices):
        x, y, z = struct.unpack_from("<3i", raw, obj + 2236 + 24*i)
        expected.add((x/256, z/256, -y/256))
    actual = set(struct.iter_unpack("<3f", b"".join(positions(single, buf, 0))))
    assert actual and actual <= expected

    for code in ("itBC225", "itBC228"):
        run("--item", items / (code + ".smd"), "--output", out / "single.glb")
        single, _ = read(out / "single.glb")
        assert single["images"][0]["name"].lower() == code.lower() + ".tga"
        assert single["materials"][0]["alphaMode"] == "MASK"
    # Restore the original reference in isolation. It must win over the sibling.
    for name in ("itBC225.smd", "itBC225.tga"):
        shutil.copyfile(items / name, out / name)
    shutil.copyfile(items / "itBC228.tga", out / "itBC221.tga")
    run("--item", out / "itBC225.smd", "--output", out / "single.glb")
    single, _ = read(out / "single.glb")
    assert single["images"][0]["name"].lower() == "itbc221.tga"

    run("--input", src / "F001.inx", "--weapon", "WV101", "--offhand", "WV101",
        "--no-animation", "--output", hero)
    doc, _ = read(hero)
    attachment(doc, "weapon", "Bip01 R Forearm")
    attachment(doc, "offhand", "Bip01 L Forearm")
    assert not doc.get("animations") and any(n["name"].lower() == "offhand_litwv101" for n in doc["nodes"])
    hero.unlink()
    for bad in [("--weapon", "WA999"), ("--weapon", "WA114", "--weapon-bone", "absent"),
                ("--head", "missing.inx"), ("--head", "Mfh-B12.inx"), ("--clips", "999"),
                ("--shield", "DS123", "--offhand", "WD101"), ("--weapon", "--shield", "DS123")]:
        assert run(*args, *bad, fails=True)
        assert not hero.exists()
