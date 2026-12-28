"""python tests/check_animation.py AssetExporter.exe ../client"""
import json
import math
from pathlib import Path
import struct
import subprocess
import sys
import tempfile


def clips(source, *flags):
    out = Path(tmp) / "clips.glb"
    subprocess.run([sys.argv[1], "--input", source, "--output", out, *flags],
                   stdout=subprocess.DEVNULL, check=True, timeout=90)
    data = out.read_bytes()
    n = struct.unpack_from("<I", data, 12)[0]
    doc = json.loads(data[20:20+n])
    binary = memoryview(data)[28+n:]

    def values(index):
        a = doc["accessors"][index]
        view = doc["bufferViews"][a["bufferView"]]
        start = view.get("byteOffset", 0) + a.get("byteOffset", 0)
        fmt = {"SCALAR": "<f", "VEC3": "<3f", "VEC4": "<4f"}[a["type"]]
        return list(struct.iter_unpack(fmt, binary[start:start+a["count"]*struct.calcsize(fmt)]))

    result = {}
    for anim in doc["animations"]:
        tracks = {}
        result[anim["extras"]["inxEntry"]] = tracks
        ends = set()
        for chan in anim["channels"]:
            target = chan["target"]
            node = doc["nodes"][target["node"]]["name"]
            sampler = anim["samplers"][chan["sampler"]]
            ts = [t for t, in values(sampler["input"])]
            samples = values(sampler["output"])
            assert len(ts) == len(samples) and ts[0] == 0
            assert all(a < b for a, b in zip(ts, ts[1:]))
            assert all(math.isfinite(x) for v in samples for x in v)
            if target["path"] == "rotation":
                assert all(abs(sum(x*x for x in q) - 1) < 1e-4 for q in samples)
            ends.add(ts[-1])
            tracks[node, target["path"]] = dict(zip([round(t*4800) for t in ts], samples))
        assert len(ends) == 1
    return result


with tempfile.TemporaryDirectory() as tmp:
    root = Path(sys.argv[2]) / "char"
    gurkob = clips(root / "monster/Gurkob/Gurkob.inx")
    head = ("Bip01 Head01", "scale")
    assert gurkob[14][head][(184-160)*160] == (0.8125, 1.83203125, 1.83203125)
    assert gurkob[15][head][(232-211)*160] == (0.984375, 1.02734375, 1.0234375)

    source = root / "npc/Barba/barba.inx"
    barba = clips(source)
    track = barba[11]["Bip01", "translation"]
    assert abs(track[0][1] - 20.722159) < 2e-6
    assert max(track) == (254-199)*160
    assert not any(path == "scale" for _, path in barba[11])

    # A cut strictly inside the gap between frames 190 and 200.
    # The second motion piece begins at 130, so 61..66 maps to 191..196.
    raw = bytearray(source.read_bytes())
    struct.pack_into("<4I", raw, 396 + 11*172 + 4, 61, 0, 0, 66)
    cut = Path(tmp) / "cut.inx"
    cut.write_bytes(raw)
    between = clips(source, "--motion-ini", cut)[11]["Bip01", "translation"]
    assert list(between) == [0, 800]
    for tick, fraction in [(0, 0.1), (800, 0.6)]:
        assert abs(between[tick][1] - (20.73061 - fraction*0.00939)) < 2e-6
