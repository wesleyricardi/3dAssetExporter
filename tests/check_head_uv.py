"""Run with python tests/check_head_uv.py AssetExporter.exe ../client"""

from collections import defaultdict
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile


def check(exe, client, folder):
    source = client / "char/tmABCD"
    subprocess.run([exe, "--player", "--class", "1", "--input-path", source,
                    "--output-path", folder, "--only-head", "Tmh-b04d.inx",
                    "--no-skeleton", "--no-motion-sets"],
                   check=True, timeout=60, stdout=subprocess.DEVNULL)
    smd = (source / "Tmh-b04d.smd").read_bytes()
    obj = struct.unpack_from("<I", smd, 36)[0]
    faces, vertices, _, links = struct.unpack_from("<4I", smd, obj + 80)
    first_face = obj + 2236 + vertices * 24
    first_link = first_face + faces * 36
    # This fixture starts with one untextured triangle. The remaining faces
    # have exactly one UV record each, in order, across three materials.
    assert (faces, links) == (891, 890)
    assert struct.unpack_from("<I", smd, first_face + 32)[0] == 0
    expected = defaultdict(bytearray)
    for i in range(links):
        material = struct.unpack_from("<H", smd, first_face + (i + 1) * 36 + 6)[0]
        uv = struct.unpack_from("<6f", smd, first_link + i * 32)
        for k in range(3):
            expected[material].extend(struct.pack("<2f", uv[k], uv[k + 3]))

    glb = (folder / "head/Tmh-b04d.glb").read_bytes()
    size = struct.unpack_from("<I", glb, 12)[0]
    doc = json.loads(glb[20:20 + size])
    binary = glb[28 + size:]
    assert doc["skins"] and not doc.get("animations")
    for prim in doc["meshes"][0]["primitives"]:
        material = prim["material"]
        if material == 1:
            continue  # No diffuse map on the first triangle.
        accessor = doc["accessors"][prim["attributes"]["TEXCOORD_0"]]
        view = doc["bufferViews"][accessor["bufferView"]]
        start = view.get("byteOffset", 0) + accessor.get("byteOffset", 0)
        assert binary[start:start + accessor["count"] * 8] == expected.pop(material), material
    assert not expected


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as tmp:
        check(Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve(), Path(tmp))
    print("OK: Fighter Tmh-b04d")
