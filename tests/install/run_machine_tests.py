"""Runs every install test in machine scope, and those of Explorer handlers in user scope too. Only for a virtual machine you throw away.

    python tests/install/run_machine_tests.py --in-vm --results <folder> [--build-dir <folder>]

Run it elevated. It adds a standard user for the user-scope tests. sandbox.py starts it in Windows Sandbox. Each test's output goes to <results>/<test>.txt and its
logs to <results>/<test>/; summary.txt is written last.
"""

import argparse
import ctypes
import ctypes.wintypes as wintypes
import secrets
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
# The second user test is last: it adds an account, and what it leaves in the first user's registry would be compared by
# the tests after it.
TESTS = [["test_install.py"], ["test_failed_upgrade.py"], ["test_upgrades.py", "rebuild"],
         ["test_upgrades.py", "lower-file-version"], ["test_upgrades.py", "name"], ["test_upgrades.py", "architecture"],
         ["test_upgrades.py", "scope"],
         ["test_services.py", "upgrade"], ["test_services.py", "failed-upgrade"], ["test_services.py", "product-name"],
         ["test_services.py", "moved"],
         ["test_shell.py", "upgrade"], ["test_shell.py", "new-name"], ["test_shell.py", "in-use"],
         ["test_shell.py", "in-use-new-name"], ["test_examples.py"],
         ["test_services.py", "renamed"],   # leaves a service behind on purpose
         ["test_second_user.py"]]
USER_TESTS = [["test_shell.py", "upgrade"], ["test_shell.py", "new-name"], ["test_shell.py", "in-use"], ["test_examples.py"]]


USER = "winstallertest3"


def run_as_standard_user(password, command, folder, timeout):
    """Runs a command as USER on this desktop, in a console of its own. Returns its exit code, or None if it can't."""
    script = folder / "run.cmd"
    script.write_text(f"@echo off\n{subprocess.list2cmdline(command)} > {folder}\\output.txt 2>&1\n", encoding="ascii")
    startup = wintypes.DWORD * 26   # STARTUPINFOW: 104 bytes, of which only the size is set
    information = (ctypes.c_void_p * 3)()   # PROCESS_INFORMATION: two handles, then two numbers
    start = startup(ctypes.sizeof(startup))
    advapi32, kernel32 = ctypes.WinDLL("advapi32", use_last_error=True), ctypes.WinDLL("kernel32", use_last_error=True)
    with_profile, new_console, unicode_environment = 1, 0x10, 0x400
    line = ctypes.create_unicode_buffer(f'cmd.exe /d /c "{script}"')
    if not advapi32.CreateProcessWithLogonW(USER, ".", password, with_profile, None, line, new_console | unicode_environment, None,
                                            str(folder), ctypes.byref(start), ctypes.byref(information)):
        (folder / "output.txt").write_text(f"CreateProcessWithLogonW failed: {ctypes.get_last_error()}\n")
        return None
    kernel32.WaitForSingleObject.argtypes = [ctypes.c_void_p, wintypes.DWORD]
    kernel32.GetExitCodeProcess.argtypes = [ctypes.c_void_p, ctypes.POINTER(wintypes.DWORD)]
    code = wintypes.DWORD()
    if kernel32.WaitForSingleObject(information[0], timeout * 1000) != 0:
        return None
    kernel32.GetExitCodeProcess(information[0], ctypes.byref(code))
    return code.value


def user_folder():
    folder = Path(tempfile.mkdtemp(prefix="winstaller-user-", dir=Path(sys.executable).anchor))
    subprocess.run(["icacls", str(folder), "/grant", "*S-1-1-0:(OI)(CI)F"], check=True, stdout=subprocess.DEVNULL)
    return folder


def prepare_standard_user(build_dir):
    """Creates USER. Returns its password, and Python, the tests and the build where USER can read them."""
    password = "Aa1!" + secrets.token_hex(5)   # at most 14 characters, or "net user" asks a question
    subprocess.run(["net", "user", USER, password, "/add"], check=True, stdout=subprocess.DEVNULL)
    if run_as_standard_user(password, [sys.executable, "-B", "-c", f"open(r'{HERE / 'harness.py'}').read()"], user_folder(), 60) == 0:
        return password, sys.executable, HERE, build_dir
    # The folders shared with the host may be closed to other accounts.
    copy = user_folder()
    pairs = [(Path(sys.base_prefix), "python", ["/xd", "Doc", "test", "__pycache__"]), (HERE, "install", []),
             (build_dir / "tests/install/testapp", "build/tests/install/testapp", ["/xd", "CMakeFiles", "lib"])]
    for source, target, more in pairs:
        subprocess.run(["robocopy", str(source), str(copy / target), "/e", "/mt", *more], stdout=subprocess.DEVNULL)
    shutil.copy(build_dir / "winstaller.exe", copy / "build")
    shutil.copytree(build_dir / "examples", copy / "build/examples")
    return password, str(copy / "python" / Path(sys.executable).name), copy / "install", copy / "build"


def main():
    parser = argparse.ArgumentParser(description="Every install test in machine scope.")
    parser.add_argument("--in-vm", action="store_true", required=True)
    parser.add_argument("--results", type=Path, required=True)
    parser.add_argument("--build-dir", type=Path, default=HERE.parents[1] / "out/ninja/ninja-debug")
    options = parser.parse_args()
    options.results.mkdir(parents=True, exist_ok=True)

    summary = []
    password, user_python, user_tests, user_build = prepare_standard_user(options.build_dir)
    for test, scope in [(test, "user") for test in USER_TESTS] + [(test, "machine") for test in TESTS]:
        name = ("user-" if scope == "user" else "") + "-".join(test).replace(".py", "")
        # On the local disk: the Windows Installer service may not reach a folder shared with the host.
        work = Path(tempfile.mkdtemp(prefix="winstaller-test-"))
        command = [sys.executable, "-B", "-X", "utf8", str(HERE / test[0]), *test[1:], "--scope", "machine", "--in-vm",
                   "--build-dir", str(options.build_dir)]
        output = options.results / f"{name}.txt"
        if scope == "user":
            folder = user_folder()
            work = folder / "work"
            code = run_as_standard_user(password, [
                user_python, "-B", "-X", "utf8", str(user_tests / test[0]), *test[1:], "--in-vm", "--build-dir", str(user_build),
                "--work-dir", str(work)], folder, 400)
            shutil.copy(folder / "output.txt", output)
        else:
            with output.open("w", encoding="utf-8") as file:
                code = subprocess.run([*command, "--work-dir", str(work)], stdout=file, stderr=subprocess.STDOUT).returncode
        logs = options.results / name
        logs.mkdir(exist_ok=True)
        for pattern in ("*.log", "second-user-*", "path-before.json"):
            for path in work.glob(pattern):
                shutil.copy(path, logs)
        # A later test refuses to start if this one left something it can't work with, and says so.
        summary.append(f"{'passed' if code == 0 else 'FAILED'}  {name}")
        print(summary[-1], flush=True)
    (options.results / "summary.txt").write_text("\n".join(summary) + "\n", encoding="utf-8")
    return 0 if all(line.startswith("passed") for line in summary) else 1


if __name__ == "__main__":
    sys.exit(main())
