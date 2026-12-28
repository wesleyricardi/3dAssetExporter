"""python tests/check_lightmaps.py AssetExporter.exe ../client"""
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile


def export(asset, *flags):
    target = Path(tmp) / "sample.glb"
    subprocess.run([sys.argv[1], "--input", asset, "--output", target, *flags],
                   stdout=subprocess.DEVNULL, check=True, timeout=180)
    data = target.read_bytes()
    n = struct.unpack_from("<I", data, 12)[0]
    doc = json.loads(data[20:n+20])
    return doc, memoryview(data)[n+28:]


with tempfile.TemporaryDirectory() as tmp:
    client = Path(sys.argv[2])
    doc, binary = export(client / "Field/SeaA/SeaA.smd")
    faces = 0
    maps = set()
    for prim in doc["meshes"][0]["primitives"]:
        mat = doc["materials"][prim["material"]]
        attr = prim["attributes"]
        info = mat.get("extras", {})
        if "lightmapTexture" not in info:
            assert "TEXCOORD_1" not in attr and "COLOR_0" not in attr
            continue
        assert info["lightmapTexCoord"] == 1
        tex = doc["textures"][info["lightmapTexture"]]
        image = doc["images"][tex["source"]]
        assert "lightingmap" in image["name"].lower() and "bufferView" in image
        maps.add(tex["source"])
        count = doc["accessors"][attr["POSITION"]]["count"]
        faces += count // 3
        uv = doc["accessors"][attr["TEXCOORD_1"]]
        colors = doc["accessors"][attr["COLOR_0"]]
        assert count == colors["count"] == uv["count"]
        offset = doc["bufferViews"][colors["bufferView"]].get("byteOffset", 0)
        assert all(0 <= x <= 1 for x, in struct.iter_unpack("<f", binary[offset:offset+count*12]))
    assert len(maps) == 15 and faces == 64637, (len(maps), faces)

    root = client / "char/tmABCD"
    for costume in ("CtmbC008", "CtmbC010"):
        doc, _ = export(root / (costume + ".smd"), "--bones", root / "m4.smb")
        assert len(doc["textures"]) == 1
        assert all("COLOR_0" not in p["attributes"] for p in doc["meshes"][0]["primitives"])
