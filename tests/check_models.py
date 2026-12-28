"""python tests/check_models.py AssetExporter.exe ../client"""
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile


def run(*flags, fails=False):
    result = subprocess.run([sys.argv[1], *flags], capture_output=True, timeout=90)
    if fails:
        assert result.returncode and b"--bones" in result.stderr
    else:
        assert result.returncode == 0, result.stderr


def body(name, number, *flags):
    run("--player", "--class", str(number), "--input-path", src, "--output-path", tmp,
        "--only-body", name + ".inx", "--no-skeleton", "--no-motion-sets", *flags)
    data = (Path(tmp) / "body" / (name + ".glb")).read_bytes()
    doc = json.loads(data[20:20 + struct.unpack_from("<I", data, 12)[0]])
    assert doc["skins"] and not doc.get("animations")
    return {p["material"]: doc["accessors"][p["indices"]]["count"] // 3
            for p in doc["meshes"][0]["primitives"]}


with tempfile.TemporaryDirectory() as tmp:
    src = Path(sys.argv[2]) / "char/tmABCD"
    assert sum(body("A001", 2).values()) == 548
    assert sum(body("A001", 2, "--all-lods").values()) == 1248
    assert sum(body("A001t", 2).values()) == 612
    normal = body("b023", 1)
    diagnostic = body("b023", 1, "--include-hidden")
    assert diagnostic.pop(0) == 260 and diagnostic.pop(3) == 14
    assert normal == diagnostic
    target = Path(tmp) / "skinned.glb"
    args = ["--input", src / "tmbB22.smd", "--output", target]
    run(*args, fails=True)
    assert not target.exists()
    run(*args, "--bones", src / "m1.smb")
    assert target.exists()
