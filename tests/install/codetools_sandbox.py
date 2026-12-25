"""Install test for codetools, only in Windows Sandbox: installs, starts, opens a folder, upgrades, uninstalls.

    python tests/install/codetools_sandbox.py <packages folder>

The folder holds old.msi and new.msi, and old.json and new.json: {"version": ..., "files": {path: SHA-256}}. This opens the
sandbox and nothing is installed on this machine. Results, with pictures of the IDE: out/sandbox/results/codetools-<time>/,
done.txt last. In the sandbox it runs itself again without elevation, because the package must not need any.
"""

import ctypes
import ctypes.wintypes as wintypes
import hashlib
import json
import os
import shutil
import subprocess
import sys
import time
import uuid
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORK = Path(r"C:\work")
GUEST_PYTHON = r"C:\test\python\python.exe"
SCRIPT = r"C:\test\install\codetools_sandbox.py"


# --- On this machine ----------------------------------------------------------------------------------------------


def start_sandbox(packages):
    from xml.sax.saxutils import escape

    from sandbox import mapped
    results = ROOT / "out/sandbox/results" / ("codetools-" + time.strftime("%Y-%m-%d-%H%M%S"))
    results.mkdir(parents=True)
    file = ROOT / "out/sandbox/codetools.wsb"
    file.write_text(
        "<Configuration>\n  <Networking>Disable</Networking>\n  <ClipboardRedirection>Disable</ClipboardRedirection>\n"
        "  <MemoryInMB>8192</MemoryInMB>\n  <MappedFolders>\n"
        + mapped(sys.base_prefix, r"C:\test\python", True) + mapped(ROOT / "tests/install", r"C:\test\install", True)
        + mapped(packages.resolve(), r"C:\test\packages", True) + mapped(results, r"C:\test\results", False)
        + "  </MappedFolders>\n  <LogonCommand><Command>"
        + escape(f"{GUEST_PYTHON} -B -X utf8 {SCRIPT} --in-sandbox")
        + "</Command></LogonCommand>\n</Configuration>\n", encoding="utf-8")
    print(results)
    os.startfile(file)


# --- In the sandbox, elevated -------------------------------------------------------------------------------------


def run_without_elevation():
    results = Path(r"C:\test\results")
    WORK.mkdir()
    subprocess.run(["icacls", str(WORK), "/grant", "*S-1-1-0:(OI)(CI)F"], check=True, stdout=subprocess.DEVNULL)
    for path in Path(r"C:\test\packages").iterdir():
        shutil.copy(path, WORK)
    script = WORK / "run.cmd"
    script.write_text(f'@echo off\n"{GUEST_PYTHON}" -B -X utf8 {SCRIPT} --steps > {WORK}\\output.txt 2>&1\n'
                      f"echo exit code %errorlevel% > {WORK}\\finished.txt\n", encoding="ascii")
    launch = subprocess.run(["runas", "/machine:amd64", "/trustlevel:0x20000", str(script)], capture_output=True, text=True)
    message = f"runas: {launch.returncode} {launch.stdout.strip()} {launch.stderr.strip()}\n"
    end = time.monotonic() + 900
    while not (WORK / "finished.txt").exists() and time.monotonic() < end:
        if not (WORK / "output.txt").exists() and time.monotonic() > end - 870:
            break   # it never started
        time.sleep(1)
    time.sleep(1)
    for path in WORK.iterdir():
        if path.suffix in (".txt", ".log", ".png"):
            shutil.copy(path, results)
    finished = WORK / "finished.txt"
    (results / "done.txt").write_text(message + (finished.read_text() if finished.exists() else "did not finish\n"))


# --- In the sandbox, without elevation ----------------------------------------------------------------------------


def windows_of(pid):
    """(handle, title, width, height) of the visible windows of a process."""
    user32 = ctypes.windll.user32
    found = []

    @ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
    def add(handle, _):
        owner = wintypes.DWORD()
        user32.GetWindowThreadProcessId(handle, ctypes.byref(owner))
        if owner.value == pid and user32.IsWindowVisible(handle):
            title = ctypes.create_unicode_buffer(300)
            rect = wintypes.RECT()
            user32.GetWindowTextW(handle, title, 300)
            user32.GetWindowRect(handle, ctypes.byref(rect))
            found.append((handle, title.value, rect.right - rect.left, rect.bottom - rect.top))
        return True

    user32.EnumWindows(add, 0)
    return found


def screenshot(name):
    script = ("Add-Type -AssemblyName System.Windows.Forms,System.Drawing;"
              "$s=[Windows.Forms.Screen]::PrimaryScreen.Bounds;$b=New-Object Drawing.Bitmap $s.Width,$s.Height;"
              "[Drawing.Graphics]::FromImage($b).CopyFromScreen(0,0,0,0,$b.Size);$b.Save($env:PICTURE)")
    subprocess.run(["powershell", "-NoProfile", "-Command", script], env={**os.environ, "PICTURE": str(WORK / name)}, timeout=60)


def steps():
    import harness
    from harness import check, related_products, subkeys
    config_id, name = "com.jimcrafton.codetools", "codetools++"
    # The harness describes the test product; the same places are compared for this one.
    harness.PRODUCT_ID, harness.NAME = config_id, name
    harness.UPGRADE_CODE = "{" + str(uuid.uuid5(harness.NAMESPACE, "upgrade\n" + config_id)).upper() + "}"
    folder = harness.PROGRAMS / name
    shortcut = harness.START_MENU / (name + ".lnk")
    session = harness.Session(WORK)
    packages = {label: json.loads((WORK / f"{label}.json").read_text(encoding="utf-8")) for label in ("old", "new")}
    project = WORK / "project"
    project.mkdir()
    (project / "main.cpp").write_text("int main() { return 0; }\n")
    check("this runs without elevation", not ctypes.windll.shell32.IsUserAnAdmin())

    def check_version(label):
        expected = packages[label]
        found = {path.relative_to(folder).as_posix(): hashlib.sha256(path.read_bytes()).hexdigest()
                 for path in folder.rglob("*") if path.is_file()}
        different = sorted(set(found.items()) ^ set(expected["files"].items()))
        check(f"exactly the {len(expected['files'])} files of {expected['version']}", not different, str(different[:6]))
        apps = harness.installed_apps(name)
        check("one entry in Installed Apps", [app[:2] for app in apps] == [(expected["version"], "Jim Crafton")], str(apps))
        check("Windows Installer knows one version", len(related_products()) == 1)
        target = harness.shortcut_target(shortcut)
        check("the shortcut points at the exe", target.lower() == str(folder / "codetools.exe").lower(), target)
        python = subprocess.run([str(folder / "claude/python/python.exe"), "-B", "-c", "import ssl, ctypes; print('works')"],
                                capture_output=True, text=True, timeout=60)
        check("the bundled Python runs", python.stdout.strip() == "works", python.stdout + python.stderr)
        # Without a login or a network, this is as far as the Claude panel can be checked.
        sdk = folder / "claude/python/Lib/site-packages/claude_agent_sdk"
        loaded = subprocess.run([str(folder / "claude/python/python.exe"), "-B", "-c", "import claude_agent_sdk, win32api; print('works')"],
                                capture_output=True, text=True, timeout=120)
        check("the Claude panel's packages load", loaded.stdout.strip() == "works", loaded.stdout + loaded.stderr)
        engine = subprocess.run([str(sdk / "_bundled/claude.exe"), "--version"], capture_output=True, text=True, timeout=120)
        check("the bundled Claude engine runs", engine.returncode == 0 and "Claude Code" in engine.stdout, engine.stdout + engine.stderr)
        start_ide(label, target)

    def start_ide(label, exe):
        # Only Windows' own folders: nothing of this test's Python may help it.
        environment = {**os.environ, "PATH": r"C:\Windows\System32;C:\Windows"}
        with (WORK / f"ide-{label}.txt").open("wb") as output:
            ide = subprocess.Popen([exe, str(project)], cwd=project, env=environment, stdout=output, stderr=output)
            opened = []
            end = time.monotonic() + 60
            while not opened and ide.poll() is None and time.monotonic() < end:
                time.sleep(1)
                opened = [w for w in windows_of(ide.pid) if str(project).lower() in w[1].replace("/", "\\").lower() and w[2] > 200]
            check("the IDE starts and opens the folder", bool(opened), f"exit code {ide.poll()}, {windows_of(ide.pid)}")
            time.sleep(10)
            check("it is still running after 10 seconds", ide.poll() is None, f"exit code {ide.poll()}")
            screenshot(f"ide-{label}.png")
            for window in opened:
                ctypes.windll.user32.PostMessageW(window[0], 0x10, 0, 0)   # WM_CLOSE
            try:
                code = ide.wait(30)
                check("it closes", code == 0, f"exit code {code}")
            except subprocess.TimeoutExpired:
                check("it closes", False, str(windows_of(ide.pid)))
                ide.kill()
                ide.wait()

    before = harness.snapshot()
    check("nothing is installed yet", not related_products() and not folder.exists())
    try:
        for label, title in (("old", "Install"), ("new", "Upgrade to")):
            print(f"{title} {packages[label]['version']}", flush=True)
            start = time.monotonic()
            check("msiexec succeeds", session.msiexec(label, "/i", WORK / f"{label}.msi") == 0)
            print(f"  {time.monotonic() - start:.0f} seconds", flush=True)
            check_version(label)
    finally:
        print("Uninstall", flush=True)
        for code in related_products():
            check("uninstalls", session.msiexec("uninstall", "/x", code) == 0)
        check("Windows Installer knows no version", not related_products())
        after = harness.snapshot()
        # Windows' own folder for shared per-user files. Windows Installer looks up its path on every install, which
        # creates it on a new Windows; the package has nothing in it.
        common = harness.PROGRAMS / "Common"
        if str(common) not in before and common.exists() and not any(common.iterdir()):
            print(f"  created by Windows, empty: {common}")
            after.discard(str(common))
        for path in sorted(after - before):
            print(f"  left behind: {path}")
        for path in sorted(before - after):
            print(f"  gone, but was there before the test: {path}")
        check("nothing left behind, nothing else removed", after == before)
        for variable in ("APPDATA", "LOCALAPPDATA"):   # the user's settings: an uninstall leaves them alone
            for path in Path(os.environ[variable]).glob("codetools*"):
                print(f"  written by the IDE itself, kept: {path}")
        print("  HKCU\\Software now has:", ", ".join(subkeys(harness.winreg.HKEY_CURRENT_USER, "Software")))
    print(f"{len(harness.failures)} failed" if harness.failures else "All passed")
    return 1 if harness.failures else 0


if __name__ == "__main__":
    argument = sys.argv[1] if len(sys.argv) == 2 else sys.exit(__doc__)
    if argument in ("--in-sandbox", "--steps"):
        if os.environ["USERNAME"] != "WDAGUtilityAccount":
            sys.exit("Only for Windows Sandbox.")
        if argument == "--steps":
            sys.argv = sys.argv[:1]   # harness reads the arguments too
            sys.exit(steps())
        run_without_elevation()
    else:
        start_sandbox(Path(argument))
