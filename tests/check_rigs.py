"""python tests/check_rigs.py AssetExporter.exe ../client"""
from pathlib import Path
import json
import struct
import subprocess
import sys
import tempfile


def export(*args):
    return subprocess.run([sys.argv[1], *args], capture_output=True, timeout=120, check=True).stdout.lower()


def entries(path, raw=None):
    with path.open("rb") as f:
        doc = json.loads(f.read(struct.unpack("<5I", f.read(20))[3]))
    if raw:
        for anim in doc["animations"]:
            extra = anim["extras"]
            base = 396 + extra["inxEntry"] * 172
            count = struct.unpack_from("<I", raw, base + 36)[0]
            expected = struct.unpack_from(f"<{count}H", raw, base + 40)
            assert extra.get("itemIndices", []) == [-1 if i == 65535 else i for i in expected]
            if expected[:2] == (397, 398):
                assert "idx18D_idx18E" in anim["name"]
    return [a["extras"]["inxEntry"] for a in doc["animations"]]


with tempfile.TemporaryDirectory() as tmp:
    base = Path(tmp)
    src = Path(sys.argv[2]) / "char/tmABCD"
    prefixes = "B A C D E F mA mB mC mD mE".split()
    masters = {}
    for number, (prefix, rig) in enumerate(zip(prefixes, [1, 1, 4, 2, 6, 8, 1, 2, 5, 3, 7]), 1):
        out = base / prefix
        log = export("--player", "--class", str(number), "--input-path", src, "--output-path", out,
                     "--only-body", prefix + "001.inx")
        assert f"bones: m{rig}.smb".encode() in log, prefix
        if rig not in masters:
            export("--input", src / f"M{rig}Bip.inx", "--output", base / "master.glb")
            masters[rig] = sorted(entries(base / "master.glb", (src / f"M{rig}Bip.inx").read_bytes()))
        actual = sorted(i for f in (out / "skeleton").rglob("*.glb") for i in entries(f))
        assert actual == masters[rig], prefix
    for number, head, rig in [(7, "Mmh-A04c", 1), (8, "Mfh-B12", 2)]:
        log = export("--player", "--class", str(number), "--input-path", src, "--output-path", base,
                     "--only-head", head + ".inx", "--no-skeleton")
        assert f"bones: m{rig}.smb".encode() in log, head
        assert (base / "head" / (head + ".glb")).is_file()
    source = src / "mA015.inx"
    assert b"from m1.smb" in export("--input", source, "--output", base / "knight.glb")
    assert b"from m3.smb" in export("--input", source, "--bones", src / "m3.smb",
                                    "--output", base / "override.glb")
