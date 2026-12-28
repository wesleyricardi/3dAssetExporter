"""python tests/check_events.py AssetExporter.exe ../client"""
from pathlib import Path
import json
import math
import struct
import subprocess
import sys
import tempfile


def export(name, *args):
    output = Path(tmp) / (name + ".glb")
    subprocess.run([sys.argv[1], "--input", root / (name + ".inx"),
                    "--output", output, *args], stdout=subprocess.DEVNULL,
                   check=True, timeout=120)
    data = output.read_bytes()
    glb = json.loads(data[20:20 + struct.unpack_from("<I", data, 12)[0]])
    return {a["extras"]["inxEntry"]: a["extras"] for a in glb["animations"]}


with tempfile.TemporaryDirectory() as tmp:
    client = Path(sys.argv[2])
    root = client / "char/monster/Gurkob"
    clips = export("Gurkob")
    assert clips[10]["loop"] and not clips[14]["loop"]
    assert math.isclose(clips[14]["eventSeconds"][0], 21/30)
    assert math.isclose(clips[15]["eventSeconds"][0], 31/30)
    root = client / "char/tmABCD"
    inx = root / "M1Bip.inx"
    clips = export("M1Bip", "--motion-ini", inx)
    raw = inx.read_bytes()
    assert len(clips) == 170
    assert export("M1Bip") == clips
    events = 0
    for index, extras in clips.items():
        base = 396 + 172 * index
        ticks = struct.unpack_from("<4I", raw, base + 20)
        events += any(ticks)
        assert extras["eventSeconds"] == [t / 4800 for t in ticks]
        assert extras["loop"] == bool(struct.unpack_from("<I", raw, base + 160)[0])
    assert events > 0

    # A legacy byte table occupies the same 104-byte field as WORD[52].
    legacy = bytearray(raw)
    for index in range(10, struct.unpack_from("<I", raw, 88460)[0]):
        base = 396 + 172 * index
        struct.pack_into("<I104s", legacy, base + 36, 4, bytes([0xff, 19, 33, 217]))
    narrow = Path(tmp) / "legacy.inx"
    narrow.write_bytes(legacy)
    clips = export("M1Bip", "--motion-ini", narrow)
    assert clips[38]["itemIndices"] == [-1, 19, 33, 217]
