"""Verify the updater against the signed channel at this commit in a temporary directory."""
import hashlib
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile
import tempfile
import zipfile


def digest(data):
    return hashlib.sha256(data).digest()


driver = Path(sys.argv[1]).resolve(strict=True)
channel = Path(sys.argv[2]).resolve(strict=True)
mac = sys.platform == "darwin"
binary = "RemoteDesktop.app/Contents/MacOS/RemoteDesktop" if mac else "RemoteDesktop"
with tempfile.TemporaryDirectory(prefix="rd-upgrade-") as tmp:
    root = Path(tmp)
    exe = root / binary
    exe.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(driver, exe)
    marker = root / "isolated-test"
    marker.write_bytes(b"test data")
    subprocess.run([exe, channel], cwd=root, check=True, timeout=420)
    if mac:
        with zipfile.ZipFile(root / "verified.archive") as package:
            expected = digest(package.read(binary))
        subprocess.run(["codesign", "--verify", "--deep", root / "RemoteDesktop.app"], check=True)
    else:
        with tarfile.open(root / "verified.archive", "r:gz") as package:
            expected = digest(package.extractfile(binary).read())
    assert digest(exe.read_bytes()) == expected != digest(driver.read_bytes())
    assert marker.read_bytes() == b"test data"
    assert (root / "update-mode").read_bytes() == b"1"
    assert not list(root.glob(".rd-update-*"))
    assert not list(root.glob("update-*.tmp"))
    print("Verified the installed executable without running the downloaded program.")
