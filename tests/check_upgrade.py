"""Exercise the published updater without touching an installed copy or user profile."""
import hashlib
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import zipfile

driver, old, new, mode = sys.argv[1:]
assert mode in ("auto", "ask", "ask-yes", "manual", "manual-yes", "settings")
with tempfile.TemporaryDirectory(prefix="rd-upgrade-") as tmp:
    root = Path(tmp)
    (root / "bin").mkdir()
    (root / "isolated-test").write_text("only test data")
    if mode == "settings":
        shutil.copy2(old, root / "bin" / "rd-client.exe")
        subprocess.run([str(Path(driver).resolve()), mode], cwd=root, check=True, timeout=30)
        sys.exit(0)
    names = ("rd-client", "rd-host", "rd-mcp", "rd-relay", "rd-service")
    expected = {}
    for package in [old, new]:
        with zipfile.ZipFile(package) as z:
            prefix = Path(package).stem + "/bin/"
            for name in names:
                data = z.read(prefix + name + ".exe")
                expected[name] = hashlib.sha256(data).digest()
                if package == old:
                    (root / "bin" / (name + ".exe")).write_bytes(data)
        if mode in ("ask", "manual"):
            break
    subprocess.run([str(Path(driver).resolve()), mode], cwd=root, check=True, timeout=165)
    assert (root / "isolated-test").read_text() == "only test data"
    for name in names:
        assert hashlib.sha256((root / "bin" / (name + ".exe")).read_bytes()).digest() == expected[name], name
