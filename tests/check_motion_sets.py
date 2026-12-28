"""Compare every modular Fighter channel against the merged motion data."""
from pathlib import Path
import json
import struct
import subprocess
import sys
import tempfile


def animations(path):
    data = path.read_bytes()
    n = struct.unpack_from("<I", data, 12)[0]
    doc = json.loads(data[20:20+n])
    binary = memoryview(data)[28+n:]

    def values(index):
        view = doc["bufferViews"][doc["accessors"][index]["bufferView"]]
        start = view.get("byteOffset", 0)
        return binary[start:start + view["byteLength"]]

    for anim in doc["animations"]:
        channels = {}
        for c in anim["channels"]:
            t = c["target"]
            sampler = anim["samplers"][c["sampler"]]
            channels[doc["nodes"][t["node"]]["name"], t["path"]] = (
                values(sampler["input"]), values(sampler["output"]))
        yield anim["extras"]["inxEntry"], (anim["extras"], channels)


with tempfile.TemporaryDirectory() as tmp:
    out = Path(tmp)
    src = Path(sys.argv[2]) / "char/tmABCD"
    subprocess.run([sys.argv[1], "--input", src / "M1Bip.inx", "--output", out / "full.glb"],
                   stdout=subprocess.DEVNULL, check=True, timeout=120)
    expected = dict(animations(out / "full.glb"))
    assert len(expected) == 170
    subprocess.run([sys.argv[1], "--player", "--input-path", src, "--class", "1",
                    "--only-body", "b022.inx", "--output-path", out],
                   stdout=subprocess.DEVNULL, check=True, timeout=120)
    files = list((out / "skeleton").rglob("*.glb"))
    assert len(files) == 14
    for path in files:
        for index, actual in animations(path):
            assert actual == expected.pop(index), (path, index)
    assert not expected
