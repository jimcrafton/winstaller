"""Shared by the install tests: what is on the machine, building the test product, running msiexec.

Every test here CHANGES THIS MACHINE while it runs: it installs the test product (com.example.winstallertest) for the
current user, and always ends by uninstalling every version of it. Nothing here deletes installed files or registry
keys: anything left behind is a bug in the package, and is reported.

Run the tests one at a time and without elevation. Logs, MSI files and the user's PATH from before the test go to
<build-dir>/install-test/.
"""

import argparse
import ctypes
import json
import os
import shutil
import subprocess
import sys
import uuid
import winreg
from pathlib import Path

PRODUCT_ID = "com.example.winstallertest"
NAME = "winstaller Test"
PUBLISHER = "Example"
EXE_NAME = "winstallertest.exe"
EXE_PATH = Path("bin") / EXE_NAME
EXTENSION = ".winstallertest"
PROGRAM_ID = PRODUCT_ID + EXTENSION
SETTINGS_KEY = r"Software\winstaller Test"
# Nested, with a space, letters outside ASCII and an empty file.
DATA_FILES = {"lib/deep folder/g\u0119\u015b \u65e5\u672c.txt": b"data", "lib/empty.txt": b"", "lib/longname one.txt": b"1",
              "lib/longname two.txt": b"2"}

# Computed here, not read from the MSI, so a change in src/guid.cpp is noticed.
NAMESPACE = uuid.UUID("4e0b6d1f-9352-4c7a-a83d-5b61f20c97e4")
UPGRADE_CODE = "{" + str(uuid.uuid5(NAMESPACE, "upgrade\n" + PRODUCT_ID)).upper() + "}"

PROGRAMS = Path(os.environ["LOCALAPPDATA"]) / "Programs"
INSTALL_FOLDER = PROGRAMS / NAME
START_MENU = Path(os.environ["APPDATA"]) / "Microsoft/Windows/Start Menu/Programs"
SHORTCUT = START_MENU / (NAME + ".lnk")
MSI_CACHE = Path(os.environ["SystemRoot"]) / "Installer"

UNINSTALL_KEY = r"Software\Microsoft\Windows\CurrentVersion\Uninstall"
INSTALLER_KEY = r"Software\Microsoft\Installer"
USER_DATA_KEY = r"SOFTWARE\Microsoft\Windows\CurrentVersion\Installer\UserData"

failures = []


def check(description, passed, details=""):
    print(("  ok    " if passed else "  FAIL  ") + description + (f" ({details})" if details and not passed else ""))
    if not passed:
        failures.append(description)


# --- What is on the machine ---------------------------------------------------------------------------------------


def open_key(root, path):
    return winreg.OpenKey(root, path, 0, winreg.KEY_READ | winreg.KEY_WOW64_64KEY)


def subkeys(root, path):
    """The names of a key's direct subkeys; empty if the key doesn't exist or can't be read."""
    names = []
    try:
        with open_key(root, path) as key:
            for index in range(winreg.QueryInfoKey(key)[0]):
                names.append(winreg.EnumKey(key, index))
    except (FileNotFoundError, PermissionError):
        pass
    return names


def value(root, path, name):
    try:
        with open_key(root, path) as key:
            return winreg.QueryValueEx(key, name)[0]
    except (FileNotFoundError, PermissionError):
        return None


def folder_entries(folder, pattern="*"):
    try:
        return {str(path) for path in folder.glob(pattern)}
    except OSError:
        return set()


def user_path():
    """The user's PATH exactly as stored: (text, registry type), or None."""
    try:
        with open_key(winreg.HKEY_CURRENT_USER, "Environment") as key:
            return winreg.QueryValueEx(key, "Path")
    except FileNotFoundError:
        return None


def snapshot():
    """Every place the install can touch, as a set of paths. Equal before and after, or something was left."""
    found = set()
    found |= folder_entries(PROGRAMS)
    found |= folder_entries(INSTALL_FOLDER, "**/*")
    found |= folder_entries(START_MENU, "**/*")
    found |= folder_entries(MSI_CACHE)
    hkcu, hklm = winreg.HKEY_CURRENT_USER, winreg.HKEY_LOCAL_MACHINE
    found.add(f"PATH {user_path()}")
    for path in ["Software", SETTINGS_KEY, r"Software\Classes", "Software\\Classes\\" + EXTENSION,
                 "Software\\Classes\\" + PROGRAM_ID, r"Software\winstaller", r"Software\winstaller" + "\\" + PRODUCT_ID, UNINSTALL_KEY,
                 INSTALLER_KEY, *(INSTALLER_KEY + "\\" + name for name in
                                  ("Products", "Features", "UpgradeCodes", "Components", "Assignments"))]:
        found |= {f"HKCU\\{path}\\{name}" for name in subkeys(hkcu, path)}
    found |= {f"HKLM\\{UNINSTALL_KEY}\\{name}" for name in subkeys(hklm, UNINSTALL_KEY)}
    for sid in subkeys(hklm, USER_DATA_KEY):
        for kind in ("Products", "Components", "Patches"):
            path = f"{USER_DATA_KEY}\\{sid}\\{kind}"
            found |= {f"HKLM\\{path}\\{name}" for name in subkeys(hklm, path)}
    return found


def related_products():
    """Product codes of every installed version, from Windows Installer itself."""
    codes = []
    while True:
        buffer = ctypes.create_unicode_buffer(39)
        if ctypes.windll.msi.MsiEnumRelatedProductsW(UPGRADE_CODE, 0, len(codes), buffer) != 0:
            return codes
        codes.append(buffer.value)


def installed_apps(display_name=NAME):
    """(version, publisher, product code) for every entry with this name in Installed Apps."""
    entries = []
    for root, path in [(winreg.HKEY_CURRENT_USER, UNINSTALL_KEY), (winreg.HKEY_LOCAL_MACHINE, UNINSTALL_KEY),
                       (winreg.HKEY_LOCAL_MACHINE, UNINSTALL_KEY.replace("Software", r"Software\WOW6432Node"))]:
        for name in subkeys(root, path):
            key = path + "\\" + name
            if value(root, key, "DisplayName") == display_name and not value(root, key, "SystemComponent"):
                entries.append((value(root, key, "DisplayVersion"), value(root, key, "Publisher"), name))
    return sorted(entries, key=str)


def exe_output(path):
    try:
        return subprocess.run([str(path)], capture_output=True, text=True, timeout=30).stdout.strip()
    except OSError as error:
        return f"cannot run: {error}"


def shortcut_target(shortcut=SHORTCUT):
    if not shortcut.exists():
        return ""
    script = "(New-Object -ComObject WScript.Shell).CreateShortcut($env:TEST_SHORTCUT).TargetPath"
    result = subprocess.run(["powershell", "-NoProfile", "-NonInteractive", "-Command", script], capture_output=True,
                            text=True, timeout=60, env={**os.environ, "TEST_SHORTCUT": str(shortcut)})
    return result.stdout.strip()


def associated_program():
    """The program Windows would open the test file type with, asked in a new process because the shell caches it."""
    script = ("import ctypes; b = ctypes.create_unicode_buffer(1024); n = ctypes.c_ulong(1024); "
              f"ctypes.windll.shlwapi.AssocQueryStringW(0, 2, '{EXTENSION}', None, b, ctypes.byref(n)); print(b.value)")
    return subprocess.run([sys.executable, "-X", "utf8", "-c", script], capture_output=True, text=True,
                          encoding="utf-8", timeout=30).stdout.strip()


# --- Actions ------------------------------------------------------------------------------------------------------


class Session:
    """Runs msiexec and keeps one log per step. Owned by main()."""

    def __init__(self, folder):
        self.folder_ = folder
        self.count_ = 0
        self.last_log = None

    def msiexec(self, name, *arguments):
        self.count_ += 1
        log = self.folder_ / f"{self.count_}-{name}.log"
        self.last_log = log
        # /qn can't show an elevation prompt, so a package that needs one fails here.
        command = ["msiexec", *map(str, arguments), "/qn", "/norestart", "/l*v", str(log)]
        code = subprocess.run(command, timeout=300).returncode
        print(f"  msiexec {name}: exit code {code}, log {log}")
        return code


def app_exe(build_dir, version):
    return build_dir / "tests/install/testapp" / version / EXE_NAME


def build(build_dir, folder, version, name=NAME, exe=None, label=""):
    """`label` goes into the MSI's file name, to keep packages apart."""
    stage = folder / "stage" / (version + label)
    if stage.exists():
        shutil.rmtree(stage)
    for path, contents in {**DATA_FILES, "lib/symbols.pdb": b"not shipped"}.items():
        (stage / path).parent.mkdir(parents=True, exist_ok=True)
        (stage / path).write_bytes(contents)
    (stage / EXE_PATH).parent.mkdir()
    shutil.copy(exe or app_exe(build_dir, version), stage / EXE_PATH)

    program = EXE_PATH.as_posix()
    config = folder / f"{version}{label}.json5"
    config.write_text(json.dumps({
        "id": PRODUCT_ID, "name": name, "version": version, "publisher": PUBLISHER,
        "source": f"stage/{version}{label}", "exclude": ["**/*.pdb"],
        "shortcuts": [{"name": name, "target": program}],
        "fileTypes": [{"ext": EXTENSION, "name": "winstaller {Test} [Document]", "open": program}],
        "path": ["bin"],
        "registry": [{"key": SETTINGS_KEY, "name": "Program", "value": "{app}/bin/" + EXE_NAME},
                     {"key": SETTINGS_KEY, "name": "Literal", "value": "#[a]{b}"}],
    }, indent=2), encoding="utf-8")
    msi = folder / f"winstallertest-{version}{label}.msi"
    subprocess.run([str(build_dir / "winstaller.exe"), "build", str(config), "--out", str(msi)], check=True,
                   stdout=subprocess.DEVNULL)
    return msi


def check_installed(version, name=NAME):
    folder = PROGRAMS / name
    exe = folder / EXE_PATH
    output = exe_output(exe)
    check(f"the exe in {exe.parent} is {version}", output == version, output)
    found = {path.relative_to(folder).as_posix(): path.read_bytes() for path in folder.glob("**/*")
             if path.is_file() and path != exe}
    check("the other files are there, and nothing else", found == DATA_FILES, str(sorted(found)))
    target = shortcut_target(START_MENU / (name + ".lnk"))
    check("the shortcut starts the exe", target.lower() == str(exe).lower() and exe_output(target) == version, target)
    apps = installed_apps(name)
    check(f"one entry in Installed Apps: {name} {version}, {PUBLISHER}",
          [app[:2] for app in apps] == [(version, PUBLISHER)], str(apps))

    hkcu = winreg.HKEY_CURRENT_USER
    description = value(hkcu, "Software\\Classes\\" + PROGRAM_ID, "")
    check("the file type has its name", description == "winstaller {Test} [Document]", str(description))
    program = associated_program()
    check("the file type opens the exe", program.lower() == str(exe).lower(), program)
    # {app} keeps the '/' that follows later names, as written in the config.
    setting = value(hkcu, SETTINGS_KEY, "Program") or ""
    check("the registry value points at the exe", Path(setting) == exe, setting)
    literal = value(hkcu, SETTINGS_KEY, "Literal")
    check("special characters arrive unchanged", literal == "#[a]{b}", str(literal))
    entries = (user_path() or ("", 0))[0].split(";")
    check("PATH has the bin folder once", entries.count(str(exe.parent)) == 1, str(entries[-3:]))


def build_versions(build_dir, folder):
    return build(build_dir, folder, "1.0.0"), build(build_dir, folder, "1.1.0")


def run_test(description, steps, build_packages=build_versions):
    """Checks the machine is clean, runs steps(session, old_msi, new_msi), then always uninstalls and compares."""
    parser = argparse.ArgumentParser(description=description + " Changes this machine while it runs.")
    parser.add_argument("--build-dir", type=Path,
                        default=Path(__file__).resolve().parents[2] / "out/ninja/ninja-debug")
    build_dir = parser.parse_args().build_dir.resolve()

    if ctypes.windll.shell32.IsUserAnAdmin():
        sys.exit("Run this without elevation: it checks that the package needs none.")
    # Exact names: something else may own these, and the test must not touch it.
    if related_products() or installed_apps() or INSTALL_FOLDER.exists() or SHORTCUT.exists():
        sys.exit(f"{NAME} is already on this machine, whole or in part. Nothing was changed.")

    if NAME.lower() in (user_path() or ("", 0))[0].lower():
        sys.exit(f"The user's PATH already has a {NAME} folder. Nothing was changed.")

    folder = build_dir / "install-test"
    folder.mkdir(exist_ok=True)
    old_msi, new_msi = build_packages(build_dir, folder)
    session = Session(folder)
    (folder / "path-before.json").write_text(json.dumps(user_path()), encoding="utf-8")
    before = snapshot()

    try:
        steps(session, old_msi, new_msi)
    finally:
        print("Uninstall")
        for code in related_products():
            check("uninstalls", session.msiexec("uninstall", "/x", code) == 0)
        check("Windows Installer knows no version", not related_products(), str(related_products()))
        after = snapshot()
        for path in sorted(after - before):
            print(f"  left behind: {path}")
        for path in sorted(before - after):
            print(f"  gone, but was there before the test: {path}")
        check("nothing left behind, nothing else removed", after == before)

    print(f"{len(failures)} failed" if failures else "All passed")
    return 1 if failures else 0
