"""Regression tests for model references outside a client directory."""
from pathlib import Path
import subprocess
import sys
import tempfile


def fails(*args):
    result = subprocess.run([sys.argv[1], *args], capture_output=True, timeout=15)
    assert result.returncode != 0
    return result.stderr.decode(errors="replace")


with tempfile.TemporaryDirectory() as tmp:
    folder = Path(tmp)
    for option in ("--only-body", "--only-head"):
        err = fails("--player", "--class", "7", "--input-path", folder,
                    "--output-path", folder / "missing", option, "nonexistent.inx")
        assert "file not found" in err and "nonexistent.inx" in err
        assert not (folder / "missing").exists()
    src = folder / "Cme009.inx"
    flags = ["--input", src, "--output", folder / "out.glb"]
    src.write_bytes(bytes(128))
    assert "Empty model reference" in fails(*flags)
    src.write_bytes(b"char\\tmABCD\\CmmbE09.ASE".ljust(128, b"\0"))
    err = fails(*flags)
    assert src.name in err and "CmmbE09.smd" in err and "Unsupported" not in err
    err = fails("--player", "--class", "11", "--input-path", folder,
                "--output-path", folder, "--only-body", src.name, "--no-skeleton")
    assert "CmmbE09.smd" in err and src.name in err
    (folder / "CmmbE09.smd").write_bytes(bytes(556))
    assert "Unsupported file format" in fails(*flags)
    assert not (folder / "out.glb").exists()
