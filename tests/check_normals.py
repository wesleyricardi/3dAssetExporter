"""python tests/check_normals.py AssetExporter.exe ../client"""
import json
import math
from pathlib import Path
import struct
import subprocess
import sys
import tempfile


def export(*flags, fail=False):
    result = subprocess.run([sys.argv[1], "--input", src / "E015.inx", "--head", "tfh-e01c.inx",
                             "--weapon", "WD120", "--offhand", "WD120", "--clips", "49,26,37,73,74",
                             "--output", out, *flags], capture_output=True, timeout=90)
    assert (result.returncode != 0) == fail, result.stderr
    if fail:
        return
    data = out.read_bytes()
    n = struct.unpack_from("<I", data, 12)[0]
    doc = json.loads(data[20:20+n])
    buf = bytearray(data[28+n:])
    normals = []
    for mesh in doc["meshes"]:
        for p in mesh["primitives"]:
            a = doc["accessors"][p["attributes"]["NORMAL"]]
            a.pop("min")
            a.pop("max")
            view = doc["bufferViews"][a["bufferView"]]
            start = view.get("byteOffset", 0)
            size = a["count"] * 12
            normals.extend(struct.iter_unpack("<3f", buf[start:start+size]))
            buf[start:start+size] = bytes(size)
    assert all(abs(math.hypot(*v)-1) < 1e-5 for v in normals)
    return (doc, buf), normals


with tempfile.TemporaryDirectory() as tmp:
    src = Path(sys.argv[2]) / "char/tmABCD"
    out = Path(tmp) / "model.glb"
    reference, flat = export("--normals", "flat")
    assert flat[::3] == flat[1::3] == flat[2::3] and len(flat) == 2862*3
    other, legacy = export()
    assert other == reference and legacy != flat
    assert export("--normals", "legacy") == (reference, legacy)
    other, smooth = export("--normals", "smooth", "--smooth-angle", "100")
    assert other == reference and smooth != flat and smooth != legacy
    assert export("--normals", "modern", "--smooth-angle", "40")[1] != smooth
    for invalid in ("-1", "181", "nan", "45x"):
        export("--normals", "smooth", "--smooth-angle", invalid, fail=True)
