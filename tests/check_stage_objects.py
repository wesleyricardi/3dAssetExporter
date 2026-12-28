"""python tests/check_stage_objects.py AssetExporter.exe ../client"""
import json
import math
from pathlib import Path
import struct
import subprocess
import sys
import tempfile


def export(path, *args):
    subprocess.run([sys.argv[1], "--input", src / path, "--output", target, *args],
                   check=True, timeout=180, stdout=subprocess.DEVNULL)
    data = target.read_bytes()
    size = struct.unpack_from("<I", data, 12)[0]
    return json.loads(data[20:20+size]), data[28+size:]


with tempfile.TemporaryDirectory() as tmp:
    target = Path(tmp) / "test.glb"
    src = Path(sys.argv[2]) / "Field/ricarten"
    manifest = Path(__file__).resolve().parents[1] / "maps/ricarten.txt"
    solo, _ = export("v-ani02.smd", "--stage-object")
    assert len(solo["meshes"]) == 1 and len(solo["images"]) == 3
    assert not solo.get("skins")
    doc, buf = export("village-2.smd", "--stage-objects", manifest)
    assert len(doc["animations"]) == 14 and len(doc["meshes"]) == 64
    assert len(doc["nodes"]) == 64 and not doc.get("skins")
    for i, anim in enumerate(doc["animations"], 1):
        assert anim["name"].lower() == f"v-ani{i:02}"
        assert anim["extras"]["loop"]
        raw = (src / (anim["name"] + ".smd")).read_bytes()
        duration = 0
        for k in range(struct.unpack_from("<I", raw, 24)[0]):
            obj = struct.unpack_from("<I", raw, 592 + k*40)[0]
            nf, nv, _, nt = struct.unpack_from("<4I", raw, obj+80)
            rot, pos = struct.unpack_from("<2I", raw, obj+684)
            end = obj+2236+nv*24+nf*36+nt*32+rot*20+pos*16
            if pos or rot:
                duration = max(duration, struct.unpack_from("<i", raw, end-(16 if pos else 20))[0])
        for ch in anim["channels"]:
            node = doc["nodes"][ch["target"]["node"]]
            assert node["mesh"] > 0 and node["name"].encode() in raw
            s = anim["samplers"][ch["sampler"]]
            a = doc["accessors"][s["input"]]
            v = doc["bufferViews"][a["bufferView"]]
            times = struct.unpack_from(f'<{a["count"]}f', buf, v.get("byteOffset", 0))
            assert times[0] == 0 and math.isclose(times[-1], duration/2000, abs_tol=2e-5)
            assert all(t < u for t, u in zip(times, times[1:]))
    for mesh in doc["meshes"][1:]:
        for p in mesh["primitives"]:
            mat = doc["materials"][p["material"]]
            tex = doc["textures"][mat["pbrMetallicRoughness"]["baseColorTexture"]["index"]]
            assert doc["images"][tex["source"]]["name"].startswith("prop_")
