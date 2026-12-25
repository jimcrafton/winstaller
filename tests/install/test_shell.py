"""Install test: Explorer handlers and a COM class through install, upgrade and uninstall. See harness.py before running it.

    python tests/install/test_shell.py upgrade|new-name|in-use|in-use-new-name [--build-dir out/ninja/ninja-debug]

A probe program asks Windows for the file's thumbnail, preview, menu and title, the way Explorer does.
In "upgrade", Windows still has the DLL loaded in a helper process for the thumbnail. A user-scope upgrade can't replace it
then: it fails and keeps the old version (docs/plan.md). In "new-name", the new version's DLL has another file name.
In the "in-use" cases a program has the old DLL loaded during the upgrade, as Explorer would.
"""

import ctypes
import subprocess
import sys
import time
import uuid

import harness
from harness import CLASS_IDS, EXTENSION, MACHINE, NAME, PROGRAMS, build, check, related_products, run_test

DLL = "shell/winstallertestshell.dll"
NEW_DLL = "shell/winstallertestshell-1.1.0.dll"
KINDS = ["thumbnail", "preview", "contextMenu"] + (["property"] if MACHINE else [])   # property handlers are per machine
OTHER_PROGRAM = "winstallertest.other"
PROBE = "tests/install/testapp/winstallertest_probe.exe"
probe_exe = None


def package(build_dir, folder, version, dll=DLL):
    global probe_exe
    probe_exe = build_dir / PROBE
    source = build_dir / "tests/install/testapp" / version / "winstallertestshell.dll"
    return build(build_dir, folder, version, label="-shell", programs={dll: source}, more={
        "shell": [{"kind": kind, "ext": EXTENSION, "dll": dll, "clsid": CLASS_IDS[kind]} for kind in KINDS],
        "com": [{"clsid": CLASS_IDS["class"], "dll": dll, "threading": "Both"}],
        # The file type belongs to another program: the handlers have to work anyway.
        "registry": [{"key": "Software/Classes/" + EXTENSION, "value": OTHER_PROGRAM},
                     {"key": "Software/Classes/" + OTHER_PROGRAM, "value": "Another program's type"}]})


def probe(*arguments):
    try:
        result = subprocess.run([str(probe_exe), *map(str, arguments)], capture_output=True, text=True, timeout=90)
        return (result.stdout + result.stderr).strip()
    except subprocess.TimeoutExpired:
        return "still running after 90 seconds"


def start_probe(*arguments):
    # In a console of its own: Restart Manager closes a console program with Ctrl+C, which everything in the console gets.
    process = subprocess.Popen([str(probe_exe), *map(str, arguments)], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True,
                               creationflags=subprocess.CREATE_NEW_CONSOLE)
    check(f"the probe is ready to {arguments[0]}", process.stdout.readline().strip() == "ready")
    return process


def finish(process):
    if process.poll() is not None:
        return process.stdout.read().strip() or f"was closed, exit code {process.returncode}"
    try:
        return process.communicate(timeout=30)[0].strip()
    except subprocess.TimeoutExpired:
        process.kill()
        return "did not end"


def wait_for_old_dll():
    """Windows keeps the thumbnail handler in a helper process for a while. Asking for a thumbnail would keep it longer."""
    start = time.monotonic()
    while time.monotonic() < start + 180:
        users = [line for line in subprocess.run(["tasklist", "/nh", "/m", "winstallertestshell*"], capture_output=True, text=True)
                 .stdout.splitlines() if ".exe" in line and "winstallertest_probe" not in line]
        if not users:
            break
        time.sleep(1)
    print(f"  no helper process has the DLL after {time.monotonic() - start:.0f} seconds")


def check_upgrade(session, new_msi):
    code = session.msiexec("upgrade", "/i", new_msi)
    print(f"  exit code {code}; 3010 means that Windows still has to delete the old DLL at the next restart")
    check("upgrades", code in (0, 3010), f"exit code {code}")
    check("Windows Installer knows one version", len(related_products()) == 1, str(related_products()))
    wait_for_old_dll()


def upgrade(session, new_msi, holder=None):
    """The upgrade. In user scope it may fail because the DLL is in use; then it has to work when nothing uses the DLL."""
    if not MACHINE:
        code = session.msiexec("upgrade-in-use", "/i", new_msi)
        if code == 0:   # it depends on what still has the DLL loaded
            check("Windows Installer knows one version", len(related_products()) == 1, str(related_products()))
            wait_for_old_dll()
            return
        check("the upgrade fails because the DLL is in use", "winstallertestshell.dll is being held in use" in
              session.last_log.read_bytes().decode("utf-16", errors="replace"), f"exit code {code}")
        check_handlers(session, "1.0.0")
        if holder is not None:
            print("  the program: " + finish(holder))
        wait_for_old_dll()
        print("Try again")
    check_upgrade(session, new_msi)


def explain_registration():
    """For a failure: what Windows has for the extension, and what kind of user this is."""
    for key in (r"HKCR\SystemFileAssociations" + "\\" + EXTENSION, "HKCR\\" + EXTENSION, "HKCR\\CLSID\\" + CLASS_IDS["thumbnail"]):
        print(subprocess.run(["reg", "query", key, "/s"], capture_output=True, text=True).stdout)
    print(subprocess.run(["reg", "query", r"HKLM\SOFTWARE\Microsoft\Windows\CurrentVersion\Policies\System", "/v", "EnableLUA"],
                         capture_output=True, text=True).stdout)
    print(subprocess.run(["whoami", "/groups", "/fo", "list"], capture_output=True, text=True).stdout)


def check_handlers(session, version):
    before = len(harness.failures)
    for kind in KINDS:
        # Windows keeps thumbnails, so every question is about a new file.
        file = session.folder_ / f"{uuid.uuid4()}{EXTENSION}"
        file.write_bytes(b"test")
        answer = probe({"contextMenu": "menu"}.get(kind, kind), file)
        check(f"the {kind} handler is {version}", answer == version, answer)
        file.unlink()
    answer = probe("class", CLASS_IDS["class"])
    check(f"the COM class is {version}", answer == version, answer)
    if len(harness.failures) > before:
        explain_registration()


def upgrade_steps(session, old_msi, new_msi, dll=DLL):
    wait_for_old_dll()   # from the test before this one
    listener = start_probe("listen")
    print("Install 1.0.0")
    check("installs", session.msiexec("install", "/i", old_msi) == 0)
    # One message from here, and at least one from Windows Installer.
    ctypes.windll.shell32.SHChangeNotify(0x08000000, 0, None, None)   # SHCNE_ASSOCCHANGED
    time.sleep(1)
    told = finish(listener)
    check("Windows Installer told Explorer that associations changed", told.isdigit() and int(told) >= 2, told)
    check_handlers(session, "1.0.0")

    print("Upgrade to 1.1.0")
    if dll == DLL:
        upgrade(session, new_msi)
    else:   # a new name has to work the first time, in both scopes
        check_upgrade(session, new_msi)
    print("  files: " + ", ".join(sorted(path.name for path in (PROGRAMS / NAME / "shell").iterdir())))
    check_handlers(session, "1.1.0")
    wait_for_old_dll()

    print("Repair without the DLL")
    (PROGRAMS / NAME / dll).unlink()
    for product in related_products():
        check("repairs", session.msiexec("repair", "/fomus", product) == 0)
    check_handlers(session, "1.1.0")


def new_name_steps(session, old_msi, new_msi):
    upgrade_steps(session, old_msi, new_msi, dll=NEW_DLL)


def in_use_steps(session, old_msi, new_msi):
    wait_for_old_dll()   # from the test before this one
    print("Install 1.0.0")
    check("installs", session.msiexec("install", "/i", old_msi) == 0)
    check_handlers(session, "1.0.0")
    holder = start_probe("hold", PROGRAMS / NAME / DLL)
    print("Upgrade to 1.1.0 while a program uses the DLL")
    upgrade(session, new_msi, holder)
    print("  the program: " + ("still runs" if holder.poll() is None else "was closed"))
    print("  files: " + ", ".join(sorted(path.name for path in (PROGRAMS / NAME / "shell").iterdir())))
    check_handlers(session, "1.1.0")
    if holder.poll() is None:
        print("  the program: " + finish(holder))


CASES = {
    "upgrade": (upgrade_steps, lambda build_dir, folder: (package(build_dir, folder, "1.0.0"), package(build_dir, folder, "1.1.0"))),
    "new-name": (new_name_steps, lambda build_dir, folder: (
        package(build_dir, folder, "1.0.0"), package(build_dir, folder, "1.1.0", dll=NEW_DLL))),
    "in-use": (in_use_steps, lambda build_dir, folder: (package(build_dir, folder, "1.0.0"), package(build_dir, folder, "1.1.0"))),
    "in-use-new-name": (in_use_steps, lambda build_dir, folder: (
        package(build_dir, folder, "1.0.0"), package(build_dir, folder, "1.1.0", dll=NEW_DLL))),
}

if __name__ == "__main__":
    case = sys.argv.pop(1) if len(sys.argv) > 1 else ""
    if case not in CASES:
        sys.exit(__doc__)
    sys.exit(run_test(f"Explorer handler {case} test.", *CASES[case]))
