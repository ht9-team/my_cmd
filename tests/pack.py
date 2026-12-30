"""Prepare both public binaries from the CI build, verifying the pinned UPX tool."""
from pathlib import Path
import hashlib
import shutil
import subprocess
import sys
import tarfile
import tempfile
import zipfile

windows = sys.platform == "win32"
version = "5.3.1"
if windows:
    archive = f"upx-{version}-win64.zip"
    digest = "9ff51d1646153b33e8c595b02a4f042fe76be6e7f0abcb752918373ac1f9af04"
    source = Path("portable/my_cmd.exe")
    base, suffix = "my_cmd", ".exe"
else:
    archive = f"upx-{version}-amd64_linux.tar.xz"
    digest = "a559745c9de96101f77cab4a71c396556181b748fcade73e51cc5a6268dcecad"
    source = Path("build/my_cmd")
    base, suffix = "my_cmd-linux-x64-musl", ""

dist = Path("dist")
dist.mkdir(exist_ok=True)
plain, packed = (dist / (base + part + suffix) for part in ("", "-upx"))
shutil.copy2(source, plain)
with tempfile.TemporaryDirectory() as folder:
    root = Path(folder)
    subprocess.run(["gh", "release", "download", "v"+version, "-R", "upx/upx",
                    "-p", archive, "-D", folder], check=True)
    path = root / archive
    if hashlib.sha256(path.read_bytes()).hexdigest() != digest:
        raise RuntimeError("Invalid UPX archive digest")
    tool = root / ("upx" + suffix)
    if windows:
        with zipfile.ZipFile(path) as z:
            tool.write_bytes(z.read(f"upx-{version}-win64/upx.exe"))
    else:
        with tarfile.open(path) as tar:
            tool.write_bytes(tar.extractfile(f"upx-{version}-amd64_linux/upx").read())
        tool.chmod(0o755)
    subprocess.run([tool, "--best", "-o", packed, plain], check=True)
    subprocess.run([tool, "-t", packed], check=True)
    if packed.stat().st_size >= plain.stat().st_size:
        raise RuntimeError("UPX did not reduce the binary size")
    print(f"{plain}: {plain.stat().st_size} bytes, {packed}: {packed.stat().st_size} bytes")
