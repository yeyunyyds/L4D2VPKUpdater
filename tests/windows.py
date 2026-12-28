"""Build a self-contained demo or exercise the Windows GUI in a temporary folder."""
import ctypes as c
from ctypes import wintypes as w
from contextlib import ExitStack
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time
import zipfile


def prepare(root, updater, fixture):
    home = root / "VPKUpdater"
    workshop = root / "left4dead2/addons/workshop"
    workshop.mkdir(parents=True)
    (home / "config").mkdir(parents=True)
    shutil.copyfile(updater, home / "Updater.exe")
    shutil.copyfile(updater, root / "bridge.exe")
    shutil.copyfile(fixture, root / "left4dead2.exe")
    payload = Path(fixture).read_bytes()
    config = {"name": "Bridge", "workshopId": "123", "checksum": "SHA256SUMS",
              "files": [{"source": "new.exe", "target": "bridge.exe"}]}
    (home / "config/bridge.json").write_text(json.dumps(config), encoding="utf8")
    with zipfile.ZipFile(workshop / "123.vpk", "w", zipfile.ZIP_DEFLATED) as archive:
        archive.writestr("new.exe", payload)
        archive.writestr("SHA256SUMS", hashlib.sha256(payload).hexdigest() + "  new.exe\n")
    return home / "Updater.exe"


if len(sys.argv) == 4:
    prepare(Path(sys.argv[3]), *sys.argv[1:3])
    sys.exit(0)

user = c.windll.user32
callback = c.WINFUNCTYPE(w.BOOL, w.HWND, w.LPARAM)
user.GetDlgItem.argtypes = [w.HWND, c.c_int]
user.GetDlgItem.restype = w.HWND
user.GetWindowThreadProcessId.argtypes = [w.HWND, c.POINTER(w.DWORD)]
user.PostMessageW.argtypes = [w.HWND, w.UINT, w.WPARAM, w.LPARAM]


def window(process, control):
    found = []
    labels = set()

    @callback
    def visit(handle, _):
        pid = w.DWORD()
        user.GetWindowThreadProcessId(handle, c.byref(pid))
        if pid.value == process.pid:
            text = c.create_unicode_buffer(256)
            user.GetWindowTextW(w.HWND(handle), text, 256)
            labels.add(text.value)
            body = user.GetDlgItem(handle, 65535)
            if body:
                user.SendMessageW(w.HWND(body), 13, 256, text)
                labels.add(text.value)
        if pid.value == process.pid and user.GetDlgItem(handle, control):
            found.append(handle)
        return True

    for _ in range(150):
        user.EnumWindows(visit, 0)
        if found:
            return found[0]
        if process.poll() is not None:
            break
        time.sleep(0.05)
    raise RuntimeError(f"Missing control {control} in {labels}, return code {process.poll()}")


def click(process, control):
    dialog = window(process, control)
    if not user.PostMessageW(user.GetDlgItem(dialog, control), 0xF5, 0, 0):
        raise RuntimeError("BM_CLICK failed")


with tempfile.TemporaryDirectory(prefix="L4D2 测试 ") as tmp, ExitStack() as stack:
    root = Path(tmp)
    updater = prepare(root, *sys.argv[1:])
    game = root / "left4dead2.exe"
    target = root / "bridge.exe"

    def launch(*args):
        process = subprocess.Popen(args)
        stack.callback(process.wait)
        stack.callback(process.kill)
        return process

    running = launch(game)
    args = [updater, "--auto", "--game-pid", str(running.pid)]
    first = launch(*args)
    window(first, 101)
    assert launch(*args).wait(5) == 1
    click(first, 2)
    assert first.wait(5) == 0
    assert launch(*args).wait(5) == 0
    manual = launch(updater)
    click(manual, 1)
    tx = updater.parent / "transactions/active"
    for _ in range(100):
        if (tx / "new0").exists():
            break
        time.sleep(0.05)
    assert (tx / "new0").exists()
    assert target.read_bytes() == updater.read_bytes()
    running.terminate()
    running.wait(5)
    assert manual.wait(10) == 0
    assert target.read_bytes() == game.read_bytes()
    assert not tx.exists()
    tx.mkdir(parents=True)
    (tx / "old0").write_bytes(b"original")
    (root / "data.bin").write_bytes(b"changed")
    journal = {"rollback": True, "wait": [], "files": [{
        "target": "data.bin", "before": hashlib.sha256(b"original").hexdigest(),
        "after": hashlib.sha256(b"changed").hexdigest()}]}
    (tx / "journal.json").write_text(json.dumps(journal), encoding="utf8")
    recovery = launch(updater, "--auto")
    click(recovery, 6)
    assert recovery.wait(10) == 0
    assert (root / "data.bin").read_bytes() == b"original"
    assert not tx.exists()

    # Both binaries have the same PE version. Only the marker advances.
    marker = root / "VERSION"
    marker.write_bytes(b"2.0.0\n")
    conf = root / "bridge.conf"
    conf.write_bytes(b"custom")
    config = {"name": "Bridge", "workshopId": "123",
              "version": {"type": "versionFile", "local": "VERSION"},
              "files": [{"source": p, "target": p} for p in ("VERSION", "bridge.exe")]}
    (updater.parent / "config/bridge.json").write_text(json.dumps(config), encoding="utf8")
    with zipfile.ZipFile(root / "left4dead2/addons/workshop/123.vpk", "w") as z:
        z.writestr("VERSION", b"2.0.1\n")
        z.writestr("bridge.exe", game.read_bytes() + b"updated")
        z.writestr("bridge.conf", b"default")
    manual = launch(updater)
    click(manual, 1)
    assert manual.wait(10) == 0
    assert marker.read_bytes() == b"2.0.1\n"
    assert target.read_bytes() == game.read_bytes() + b"updated"
    assert conf.read_bytes() == b"custom"
