"""Independent ZIP reader and end-to-end file content check."""
from pathlib import Path
import tempfile
import zipfile
import subprocess
import sys

with tempfile.TemporaryDirectory(prefix="RD files ") as tmp:
    path = Path(tmp)
    (path / "Folder/Тест/empty").mkdir(parents=True)
    data = bytes(range(251)) * 5000
    (path / "Folder/Тест/лист.txt").write_bytes(data)
    (path / "Folder/a.txt").write_bytes(b"")
    (path / "source.dat").write_bytes(data)
    subprocess.run([sys.argv[1]], cwd=tmp, check=True, timeout=20)
    assert (path / "received.dat").read_bytes() == data
    assert not (path / "received.dat.rdpart").exists()
    with zipfile.ZipFile(path / "Folder.zip") as archive:
        assert archive.testzip() is None
        assert archive.read("Folder/Тест/лист.txt") == data
        assert archive.read("Folder/a.txt") == b""
        assert archive.getinfo("Folder/Тест/empty/").is_dir()
