"""python tests/check_collision.py AssetExporter.exe ../client"""
import json
from pathlib import Path
import subprocess
import sys
import tempfile


def count(doc):
    return sum(doc["accessors"][p["indices"]]["count"] // 3
               for mesh in doc["meshes"] for p in mesh["primitives"])


with tempfile.TemporaryDirectory() as tmp:
    src = Path(sys.argv[2]) / "Field/SeaA/SeaA.smd"
    visual = Path(tmp) / "stage.gltf"
    collision = Path(tmp) / "collision.gltf"
    for flags, expected in [([], 70135), (["--collision-walls-only"], 5292)]:
        subprocess.run([sys.argv[1], "--input", src, "--output", visual, "--no-textures",
                        "--collision-output", collision, *flags], check=True, timeout=90)
        stage = json.loads(visual.read_bytes())
        physics = json.loads(collision.read_bytes())
        assert count(stage) == 77191
        assert count(physics) == expected
        assert stage["nodes"][0]["rotation"] == physics["nodes"][0]["rotation"]
        assert "TEXCOORD_0" not in physics["meshes"][0]["primitives"][0]["attributes"]
