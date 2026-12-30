"""CI-only SSH interoperability fixture. No system shell, external hosts or persistent keys."""
import asyncio
import sys
from pathlib import Path
import shutil
import traceback
import tempfile

import asyncssh


class LocalServer(asyncssh.SSHServer):
    def begin_auth(self, username):
        # This disposable process only speaks the test protocol below.
        return username != "fixture"


async def interactive(process):
    try:
        await echo_fixture(process)
    except BaseException:
        traceback.print_exc()
        raise


async def echo_fixture(process):
    if process.command or not process.term_type:
        process.exit(1)
        return
    initial = process.term_size[:2]
    print(f"Remote PTY {initial}", flush=True)
    process.stdout.write("REMOTE-READY\r\n")
    resized = False
    line = ""
    while True:
        try:
            ch = await asyncio.wait_for(process.stdin.read(1), 18)
        except asyncssh.TerminalSizeChanged as change:
            if (change.width, change.height) != initial:
                resized = True
                process.stdout.write("SIZE-UPDATED\r\n")
            continue
        if not ch:
            print("Remote EOF",flush=True)
            break
        if ch not in "\r\n":
            line += ch
            continue
        if line.strip() == "test-input-中文":
            process.stdout.write("SSH-OK 中文回显\r\n")
        if line.strip() == "finish":
            break
        line = ""
    process.exit(0 if resized else 1)


async def run(*args, expect_ok=True):
    child = await asyncio.create_subprocess_exec(*map(str, args), stdin=asyncio.subprocess.DEVNULL,
                stdout=asyncio.subprocess.PIPE, stderr=asyncio.subprocess.STDOUT)
    try:
        output, _ = await asyncio.wait_for(child.communicate(), 40)
    except asyncio.TimeoutError:
        child.kill()
        await child.wait()
        raise
    if "--licenses" not in args:
        print(output.decode("utf-8", errors="replace").strip(), flush=True)
    if not expect_ok and b"Host key not in manually configured list" not in output:
        raise RuntimeError("Did not receive explicit host key rejection")
    if (child.returncode == 0) != expect_ok:
        raise RuntimeError(f"{args[0]} returned {child.returncode}")
    return output


async def check(root):
    host = "127.0.0.1"
    store = root / "files"
    store.mkdir()
    key = asyncssh.generate_private_key("ssh-ed25519")
    server = await asyncssh.create_server(LocalServer, host, 0, server_host_keys=[key],
                process_factory=interactive, line_editor=False, allow_scp=True,
                sftp_factory=lambda chan: asyncssh.SFTPServer(chan, chroot=str(store)))
    async with server:
        port = str(server.get_port())
        pin = key.get_fingerprint()
        pkg = root / "My Cmd"
        pkg.mkdir()
        exe = pkg / "renamed terminal.exe"
        shutil.copy2(sys.argv[1] if len(sys.argv)>1 else "portable/my_cmd.exe", exe)
        for tool in ("plink", "pscp", "psftp"):
            output = await run(exe, "--" + tool, "-V")
            if (tool + ": Release 0.85").encode() not in output:
                raise RuntimeError("Unexpected embedded client version")
        notices = (await run(exe, "--licenses")).replace(b"\r", b"")
        for path in (["putty/LICENCE", "tomlplusplus/LICENSE", "md4c/LICENSE.md"] if sys.platform == "win32" else ["putty/LICENCE"]):
            if (Path("third_party")/path).read_bytes().replace(b"\r", b"") not in notices:
                raise RuntimeError("Missing upstream license " + path)
        print("Embedded licenses OK", flush=True)
        if list(pkg.iterdir()) != [exe]:
            raise RuntimeError("Unexpected files before adding the optional profile")
        with (pkg / "settings.toml").open("a", encoding="utf-8") as config:
            config.write(f'\n[[remote]]\nname="Loop"\nhost="{host}"\nport={port}\n'
                         f'user="fixture"\nhost_key="{pin}"\n')
        common = ["-batch", "-P", port, "-l", "fixture", "-hostkey"]
        wrong = asyncssh.generate_private_key("ssh-ed25519").get_fingerprint()
        await run(exe, "--plink", "-ssh", *common, wrong, host, expect_ok=False)
        print("Rejected mismatched host key", flush=True)
        payload = bytes(range(256)) * 300
        (root/"send.txt").write_bytes(payload)
        await run(exe, "--pscp", "-sftp", *common, pin, root/"send.txt", host+":/roundtrip.txt")
        listing = await run(exe, "--pscp", "-sftp", "-ls", *common, pin, host+":/")
        if b"roundtrip.txt" not in listing:
            raise RuntimeError("Missing PSCP directory entry")
        commands = root/"commands.txt"
        commands.write_text(f'ls /\nget /roundtrip.txt "{root/"receive.txt"}"\nquit\n', encoding="utf-8")
        listing = await run(exe, "--psftp", *common, pin, "-b", commands, host)
        if b"roundtrip.txt" not in listing:
            raise RuntimeError("Missing PSFTP directory entry")
        if (root/"receive.txt").read_bytes()!=payload:
            raise RuntimeError("SFTP payload mismatch")
        print("PSCP upload and PSFTP download match byte for byte", flush=True)
        await run(exe, "--pscp", "-scp", *common, pin, root/"send.txt", host+":/scp.bin")
        if (store/"scp.bin").read_bytes() != payload:
            raise RuntimeError("SCP payload mismatch")
        print("Forced SCP protocol upload OK", flush=True)
        if sys.platform == "win32":
            await run(Path("build/Release/gui_tests.exe").resolve(), exe, "--remote")
        if set(pkg.iterdir()) != {exe, pkg/"settings.toml"}:
            raise RuntimeError("Unexpected runtime files in the application directory")
        print("Renamed standalone executable and optional profile OK", flush=True)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as directory:
        asyncio.run(check(Path(directory)))
