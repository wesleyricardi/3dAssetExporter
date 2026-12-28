"""Run with Pillow installed: python tests/check_opacity.py AssetExporter.exe ../client"""

import io
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

from PIL import Image


def export(exe, source, folder, *flags):
    target = folder / (source.stem + ".gltf")
    subprocess.run([exe, "--input", source, "--output", target, *flags], check=True,
                   stdout=subprocess.DEVNULL, timeout=60)
    data = json.loads(target.read_bytes())
    assert data["meshes"][0]["primitives"], source
    result = {}
    for material in data["materials"]:
        slot = material["pbrMetallicRoughness"].get("baseColorTexture")
        mode = material.get("alphaMode", "OPAQUE")
        if slot is None:
            assert mode == "OPAQUE"
            continue
        image = data["images"][data["textures"][slot["index"]]["source"]]
        with Image.open(folder / image["uri"]) as png:
            result[image["name"].lower()] = mode, png.copy()
    return result


def check(exe, client, folder):
    barba = export(exe, client / "char/npc/Barba/barba.inx", folder)
    assert set(barba) == {"npc-tt.bmp", "npcb07.bmp", "npch07.bmp"}
    fighter = export(exe, client / "char/tmABCD/tmbB20.smd", folder,
                     "--bones", client / "char/tmABCD/m1.smb")
    assert len(fighter) == 3
    # Genuine gradual transparency in the interior must still blend, even
    # alongside fully transparent pixels and an opaque area in the same TGA.
    items = client / "image/Sinimage/Items/DropItem"
    tool = folder / "itWD120.smd"
    shutil.copyfile(items / tool.name, tool)
    gradient = Image.new("RGBA", (32, 32))
    gradient.putdata([(255, 128, 64, min(255, x*10)) for y in range(32) for x in range(32)])
    gradient.save(folder / "itWD120_1.tga")
    mode, png = export(exe, tool, folder)["itwd120_1.tga"]
    assert mode == "BLEND" and png.getchannel("A").tobytes() == gradient.getchannel("A").tobytes()
    magician = client / "char/tmABCD/MmhD01A.smd"
    for flags, alpha in [((), 0.5), (("--force-opaque",), 1.0)]:
        export(exe, magician, folder, "--bones", client / "char/tmABCD/m3.smb", *flags)
        data = json.loads((folder / "MmhD01A.gltf").read_bytes())
        for index in (3, 5):
            mat = data["materials"][index]
            assert mat["pbrMetallicRoughness"]["baseColorFactor"][3] == alpha
            assert mat.get("alphaMode", "OPAQUE") == ("BLEND" if alpha < 1 else "OPAQUE")
    sea = export(exe, client / "Field/SeaA/SeaA.smd", folder)
    for mode, png in [*barba.values(), *fighter.values(), sea["stonestatue_h.bmp"]]:
        assert mode == "OPAQUE" and png.mode == "RGB"

    # Self-referenced opacity must preserve every alpha sample, including soft edges.
    for name in ("ocean_plant03.tga", "wf005.tga", "l-q.tga"):
        mode, png = sea[name]
        assert mode == "MASK"
        raw = bytearray((client / "Field/SeaA" / name).read_bytes())
        if raw[:2] == b"G8":
            raw[:2] = b"\0\0"
            for i in range(2, 18):
                raw[i] = (raw[i] - i * i) & 255
        with Image.open(io.BytesIO(raw)) as src:
            assert png.getchannel("A").tobytes() == src.getchannel("A").tobytes(), name
    assert sea["l-i.tga"][0] == "BLEND"


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as tmp:
        check(Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve(), Path(tmp))
    print("OK: Barba, Fighter, gradient, Magician, SeaA")
