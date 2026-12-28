"""python tests/check_head_inf.py AssetExporter.exe ../client"""
import json
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile


def export(source, number, *args):
    result = subprocess.run([sys.argv[1], "--player", "--class", str(number), "--input-path", source,
                             "--output-path", out, "--no-skeleton", *args],
                            capture_output=True, timeout=60)
    assert result.returncode == 0, result.stderr
    return result.stdout.lower()


def faces(name):
    glb = (out / "head" / (name + ".glb")).read_bytes()
    doc = json.loads(glb[20:20 + struct.unpack_from("<I", glb, 12)[0]])
    assert doc["skins"] and not doc.get("animations")
    return sum(doc["accessors"][p["indices"]]["count"] // 3
               for m in doc["meshes"] for p in m["primitives"])


with tempfile.TemporaryDirectory() as tmp:
    src = Path(sys.argv[2]) / "char/tmABCD"
    out = Path(tmp) / "out"
    for index, (primary, full) in enumerate([(504, 1498), (439, 1309), (482, 1426)], 1):
        head = f"Tmh-C0{index}c"
        for flags, expected in [([], primary), (["--all-lods"], full)]:
            log = export(src, 3, "--only-head", head + ".inf", *flags)
            assert b"bones: m4.smb" in log and faces(head) == expected

    # Isolate the pair so the batch test does not export the entire class.
    pair = Path(tmp) / "pair"
    pair.mkdir()
    for file in ("Mmh-A04c.inx", "MmhA04c.smd", "M1Bip.inx", "m1.smb"):
        shutil.copyfile(src / file, pair / file)
    (pair / "Mmh-A04c.inf").write_text("invalid text to check INX precedence")
    log = export(pair, 7, "--bones", pair / "m1.smb")
    assert log.count(b"[head]") == 1 and b"mmh-a04c.inx ->" in log
    assert faces("Mmh-A04c") > 0
    log = export(pair, 7, "--only-head", "Mmh-A04c.inf")
    assert b"bones: m1.smb" in log
