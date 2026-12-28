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
    config = {"name": "Bridge", "workshopId": "123", "changelog": "notes.txt", "checksum": "SHA256SUMS",
              "files": [{"source": "new.exe", "target": "bridge.exe"}]}
    (home / "config/bridge.json").write_text(json.dumps(config), encoding="utf8")
    with zipfile.ZipFile(workshop / "123.vpk", "w", zipfile.ZIP_DEFLATED) as archive:
        archive.writestr("new.exe", payload)
        archive.writestr("notes.txt", "Bridge 2.0.0\n模拟更新，演示替换文件与版本检测。")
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
    package = root / "left4dead2/addons/workshop/123.vpk"
    late = package.with_name("456.vpk")
    late_config = updater.parent / "config/late.json"
    shutil.copyfile(updater, root / "late.exe")
    late_config.write_text(json.dumps({"name": "Late", "workshopId": "456",
        "files": [{"source": "new.exe", "target": "late.exe"}]}), encoding="utf8")
    first = launch(*args)
    window(first, 101)
    assert launch(*args).wait(5) == 1
    click(first, 2)
    assert first.wait(5) == 0
    assert launch(*args).wait(5) == 0
    shutil.copyfile(package, late)
    second = launch(*args)
    rows = user.GetDlgItem(window(second, 101), 101)
    assert user.SendMessageW(w.HWND(rows), 0x18B, 0, 0) == 1
    click(second, 2)
    assert second.wait(5) == 0
    assert launch(*args).wait(5) == 0
    late_config.unlink()
    manual = launch(updater)
    click(manual, 1)
    tx = updater.parent / "transactions/active"
    for _ in range(100):
        if (tx / "new0").exists():
            break
        time.sleep(0.05)
    assert (tx / "new0").exists()
    assert target.read_bytes() == updater.read_bytes()
    restarted = launch(game)
    running.terminate()
    running.wait(5)
    time.sleep(1)
    assert manual.poll() is None and target.read_bytes() == updater.read_bytes()
    restarted.terminate()
    restarted.wait(5)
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

    # A shared archive can back more rows than fit in either window.
    with zipfile.ZipFile(root / "left4dead2/addons/workshop/123.vpk", "a") as z:
        z.writestr("notes.txt", "New features\n" * 60)
        z.writestr("large.bin", b"x" * (32 << 20), zipfile.ZIP_DEFLATED)
    config["changelog"] = "notes.txt"
    (updater.parent / "config/bridge.json").write_text(json.dumps(config), encoding="utf8")
    for index in range(100):
        name = f"Plugin-{index:02}"
        (root / name).write_text("1.0", encoding="ascii")
        project = {"name": name, "workshopId": "123", "changelog": "notes.txt",
                   "version": {"type": "versionFile", "local": name},
                   "files": [{"source": "VERSION", "target": name}]}
        if index == 1:
            large = "安装目录/" + "长路径" * 34 + ".bin"
            project["files"].append({"source": "large.bin", "target": large})
        (updater.parent / f"config/{name}.json").write_text(json.dumps(project), encoding="utf8")

    def send(handle, message, wp=0, lp=0):
        return user.SendMessageW(w.HWND(handle), message, wp, lp)

    batch = launch(updater, "--auto")
    panel = window(batch, 101)
    rows = user.GetDlgItem(panel, 101)
    assert send(rows, 0x18B) == 100  # LB_GETCOUNT
    assert send(rows, 0x190) == 100  # LB_GETSELCOUNT
    send(rows, 0x20A, (-120 << 16) & 0xffffffff)
    assert send(rows, 0x18E) > 0  # LB_GETTOPINDEX
    send(user.GetDlgItem(panel, 132), 0xF5)
    assert send(rows, 0x190) == 0
    send(user.GetDlgItem(panel, 132), 0xF5)
    assert send(rows, 0x190) == 100
    click(batch, 2)
    assert batch.wait(5) == 0

    manager = launch(updater)
    panel = window(manager, 130)
    rows = user.GetDlgItem(panel, 101)
    assert send(rows, 0x18B) == 101
    for control, expected in [(104, "检查更新"), (2, "关闭")]:
        label = c.create_unicode_buffer(64)
        send(user.GetDlgItem(panel, control), 13, 64, label)
        assert label.value == expected

    # The first row is the up-to-date bridge. Open its long notes without
    # blocking the test thread on the modal dialog.
    user.GetWindowLongW.argtypes = [w.HWND, c.c_int]
    assert not user.GetWindowLongW(user.GetDlgItem(panel, 130), -16) & 0x800000
    assert user.GetWindowLongW(user.GetDlgItem(panel, 131), -16) & 0xF == 0xB
    assert user.PostMessageW(rows, 0x201, 1, (20 << 16) | 60)
    detail = window(manager, 140)
    notes = user.GetDlgItem(detail, 140)
    assert not user.GetWindowLongW(notes, -16) & (0x800000 | 0x200000)
    assert user.GetDlgItem(detail, 141)
    send(notes, 0x20A, (-120 << 16) & 0xffffffff)
    assert send(notes, 0xCE) > 0  # EM_GETFIRSTVISIBLELINE
    send(detail, 0x111, 2)
    assert send(rows, 0x18B) == 101

    # Verify that both operations preserve the original HWND and scroll offset.
    send(rows, 0x197, 8)  # LB_SETTOPINDEX
    send(user.GetDlgItem(panel, 104), 0xF5)
    assert user.GetDlgItem(panel, 101) == rows
    assert send(rows, 0x18E) == 8
    rect = w.RECT()
    user.GetClientRect(w.HWND(rows), c.byref(rect))
    dpi = user.GetDpiForWindow(w.HWND(panel))
    switch = rect.right - round(72 * dpi / 96) + (send(rows, 0x1A1, 0) // 2 << 16)
    for expected in [99, 100]:
        send(rows, 0x201, 1, switch)
        send(rows, 0x202, 0, switch)
        assert user.GetDlgItem(panel, 101) == rows
        assert send(rows, 0x18E) == 8
        assert send(rows, 0x190) == expected
    send(user.GetDlgItem(panel, 130), 0xC, 0, c.c_wchar_p("Plugin-25"))
    assert send(rows, 0x18B) == 1
    click(manager, 1)
    assert manager.wait(10) == 0
    assert (root / "Plugin-25").read_text().strip() == "2.0.1"
    assert (root / "Plugin-24").read_text() == "1.0"

    manager = launch(updater)
    panel = window(manager, 130)
    search = user.GetDlgItem(panel, 130)
    send(search, 0xC, 0, c.c_wchar_p("Plugin-0"))
    send(user.GetDlgItem(panel, 134), 0xF5)
    assert send(user.GetDlgItem(panel, 101), 0x18B) == 101
    send(search, 0xC, 0, c.c_wchar_p("Plugin-0"))
    with (root / "Plugin-00").open("rb"):
        click(manager, 1)
        window(manager, 6)
        assert (root / "Plugin-00").read_text() == "1.0"
        assert (root / "Plugin-01").read_text().strip() == "2.0.1"
        assert (root / large).stat().st_size == 32 << 20
    click(manager, 6)
    assert manager.wait(15) == 0
    assert (root / "Plugin-00").read_text().strip() == "2.0.1"

    # Simulate a removed monitor and a malformed third-party configuration.
    prefs = updater.parent / "preferences.json"
    state = json.loads(prefs.read_text(encoding="utf8"))
    state["window"] = [-30000, -30000, 720, 520]
    prefs.write_text(json.dumps(state), encoding="utf8")
    invalid = updater.parent / "config/broken.json"
    invalid.write_text("{", encoding="utf8")
    manager = launch(updater)
    panel = window(manager, 130)
    assert user.MonitorFromWindow(w.HWND(panel), 0)
    assert send(user.GetDlgItem(panel, 101), 0x18B) == 102
    click(manager, 2)
    assert manager.wait(5) == 3
    invalid.unlink()

    # A Workshop download replaces the package after consent was prepared.
    manager = launch(updater)
    panel = window(manager, 130)
    send(user.GetDlgItem(panel, 130), 0xC, 0, c.c_wchar_p("Plugin-24"))
    with zipfile.ZipFile(root / "left4dead2/addons/workshop/123.vpk", "a") as z:
        z.writestr("changed.txt", "changed")
    click(manager, 1)
    summary = window(manager, 6)
    send(summary, 0x111, 2)
    assert manager.wait(5) == 3
    assert (root / "Plugin-24").read_text() == "1.0"
    assert not tx.exists()

    # A changed package during the actual game wait invalidates staged files.
    running = launch(game)
    manager = launch(updater)
    panel = window(manager, 130)
    send(user.GetDlgItem(panel, 130), 0xC, 0, c.c_wchar_p("Plugin-24"))
    click(manager, 1)
    window(manager, 124)
    with zipfile.ZipFile(package, "a") as z:
        z.writestr("during-wait.txt", "changed")
    running.terminate()
    running.wait(5)
    window(manager, 6)
    click(manager, 2)
    assert manager.wait(5) == 3
    assert (root / "Plugin-24").read_text() == "1.0" and not tx.exists()

    # After a stop failure, retry also resumes the remaining selection.
    stop_file = updater.parent / "config/Plugin-10.json"
    stop = json.loads(stop_file.read_text())
    stop["options"] = {"onFailure": "stop"}
    stop_file.write_text(json.dumps(stop))
    manager = launch(updater)
    panel = window(manager, 130)
    send(user.GetDlgItem(panel, 130), 0xC, 0, c.c_wchar_p("Plugin-1"))
    with (root / "Plugin-10").open("rb"):
        click(manager, 1)
        window(manager, 6)
        assert (root / "Plugin-11").read_text() == "1.0"
    click(manager, 6)
    assert manager.wait(15) == 0
    for index in range(10, 20):
        assert (root / f"Plugin-{index}").read_text().strip() == "2.0.1"

    invalid.write_text("{")
    manager = launch(updater)
    panel = window(manager, 130)
    invalid.unlink()
    send(user.GetDlgItem(panel, 104), 0xF5)
    click(manager, 2)
    assert manager.wait(5) == 0

    prefs.write_bytes(b'{"projects":{"bridge":{"disabled":"invalid"}}}')
    original = prefs.read_bytes()
    assert launch(updater, "--auto").wait(5) == 3
    assert prefs.read_bytes() == original
    manager = launch(updater)
    window(manager, 6)
    click(manager, 2)
    assert manager.wait(5) == 3 and prefs.read_bytes() == original
    manager = launch(updater)
    click(manager, 6)
    window(manager, 130)
    click(manager, 2)
    assert manager.wait(5) == 0
    assert prefs.with_suffix(".json.bak").read_bytes() == original
    assert isinstance(json.loads(prefs.read_text()), dict)

    # Do not remove a new file modified externally during recovery.
    tx.mkdir(parents=True)
    added = root / "added.bin"
    added.write_bytes(b"new")
    journal = {"rollback": True, "wait": [], "files": [{"target": "added.bin",
               "before": "", "after": hashlib.sha256(b"new").hexdigest()}]}
    (tx / "journal.json").write_text(json.dumps(journal))
    running = launch(game)
    recovery = launch(updater, "--auto")
    click(recovery, 6)
    window(recovery, 124)
    added.write_bytes(b"external")
    running.terminate()
    running.wait(5)
    window(recovery, 140)
    click(recovery, 2)
    assert recovery.wait(5) == 5
    assert added.read_bytes() == b"external" and (tx / "journal.json").exists()
