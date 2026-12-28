"""Exercise the production ZIP path against harmless non-executable fixtures."""
from pathlib import Path
import tempfile
import zipfile
import subprocess
import sys

names = ("rd-client", "rd-host", "rd-mcp", "rd-relay", "rd-service")
for locked in (False, True):
    with tempfile.TemporaryDirectory(prefix="RD test ") as temp:
        root = Path(temp)
        dest = root / "bin"
        stage = root / "stage"
        dest.mkdir()
        stage.mkdir()
        if locked:
            (root / "test-lock").touch()
        with zipfile.ZipFile(stage / "package.zip", "w", zipfile.ZIP_DEFLATED) as z:
            for name in names:
                file = name + ".exe"
                (dest / file).write_bytes(b"old")
                z.writestr("Remote-Desktop-0.0.1-win64/bin/" + file, b"updated")
        (dest / "notes.txt").write_bytes(b"keep")
        subprocess.run([sys.argv[1]], cwd=root, check=True, timeout=20)
        assert sorted(f.name for f in dest.iterdir()) == sorted(
            ["notes.txt"] + [name + ".exe" for name in names])
        assert (dest / "notes.txt").read_bytes() == b"keep"
        for name in names:
            assert (dest / (name + ".exe")).read_bytes() == (b"old" if locked else b"updated")
print("Exclusive staging, ZIP install, locked file rollback and unrelated data passed.")
