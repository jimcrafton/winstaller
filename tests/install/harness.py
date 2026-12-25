"""Shared by the install tests: what is on the machine, building the test product, running msiexec.

Every test here CHANGES THIS MACHINE while it runs: it installs the test product (com.example.winstallertest) and always
ends by uninstalling every version of it. Nothing here deletes installed files or registry keys: anything left behind is
a bug in the package, and is reported.

Run the tests one at a time. Logs, MSI files and the PATH from before the test go to <build-dir>/install-test/, or to
--work-dir.

--scope user (the default) installs for the current user, without elevation.
--scope machine installs for everyone, elevated, and only in a virtual machine: see sandbox.py and run_machine_tests.py.
"""

import argparse
import ctypes
import json
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import time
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
SERVICE = "winstallertestservice"   # the start of every test service's name
CLASS_IDS = {kind: "{7C0D9A5E-3B1F-4E62-9D47-5A8E1F20C6%02X}" % index
             for index, kind in enumerate(["thumbnail", "preview", "contextMenu", "property", "class"])}
DATA_FILES = {"lib/deep folder/g\u0119\u015b \u65e5\u672c.txt": b"data", "lib/empty.txt": b"", "lib/longname one.txt": b"1",
              "lib/longname two.txt": b"2"}

# Computed here, not read from the MSI, so a change in src/guid.cpp is noticed.
NAMESPACE = uuid.UUID("4e0b6d1f-9352-4c7a-a83d-5b61f20c97e4")
UPGRADE_CODE = "{" + str(uuid.uuid5(NAMESPACE, "upgrade\n" + PRODUCT_ID)).upper() + "}"

PARSER = argparse.ArgumentParser(description="Install test. Changes this machine while it runs.")
PARSER.add_argument("--build-dir", type=Path, default=Path(__file__).resolve().parents[2] / "out/ninja/ninja-debug")
PARSER.add_argument("--work-dir", type=Path, help="for logs and packages; default: <build-dir>/install-test")
PARSER.add_argument("--scope", choices=["user", "machine"], default="user")
PARSER.add_argument("--in-vm", action="store_true", help="confirms that this is a virtual machine you can throw away")
# The paths below depend on the scope. run_test() parses again, and rejects what is unknown here.
MACHINE = PARSER.parse_known_args()[0].scope == "machine"

USER_START_MENU = Path(os.environ["APPDATA"]) / "Microsoft/Windows/Start Menu/Programs"
USER_PROGRAMS = Path(os.environ["LOCALAPPDATA"]) / "Programs"
if MACHINE:
    PROGRAMS = Path(os.environ["ProgramW6432"])
    X86_PROGRAMS = Path(os.environ["ProgramFiles(x86)"])
    START_MENU = Path(os.environ["ProgramData"]) / "Microsoft/Windows/Start Menu/Programs"
    SCOPE_ROOT = winreg.HKEY_LOCAL_MACHINE
    ENVIRONMENT_KEY = r"SYSTEM\CurrentControlSet\Control\Session Manager\Environment"
else:
    PROGRAMS = X86_PROGRAMS = USER_PROGRAMS
    START_MENU = USER_START_MENU
    SCOPE_ROOT = winreg.HKEY_CURRENT_USER
    ENVIRONMENT_KEY = "Environment"
INSTALL_FOLDER = PROGRAMS / NAME
SHORTCUT = START_MENU / (NAME + ".lnk")
MSI_CACHE = Path(os.environ["SystemRoot"]) / "Installer"
ICON_CACHE = Path(os.environ["APPDATA"]) / "Microsoft/Installer"   # in user scope

UNINSTALL_KEY = r"Software\Microsoft\Windows\CurrentVersion\Uninstall"
INSTALLER_KEY = r"Software\Microsoft\Installer"
USER_DATA_KEY = r"SOFTWARE\Microsoft\Windows\CurrentVersion\Installer\UserData"

failures = []


def check(description, passed, details=""):
    print(("  ok    " if passed else "  FAIL  ") + description + (f" ({details})" if details and not passed else ""))
    if not passed:
        failures.append(description)


# --- What is on the machine ---------------------------------------------------------------------------------------


def comparable_path(stored):
    """A stored PATH without one ";" at its very end: Windows Installer drops that, a known limit (docs/plan.md)."""
    if stored is None:
        return None
    text, kind = stored
    return (text[:-1] if text.endswith(";") else text), kind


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


def value_names(root, path):
    """The names of a key's values; empty if the key doesn't exist or can't be read."""
    try:
        with open_key(root, path) as key:
            return [winreg.EnumValue(key, index)[0] for index in range(winreg.QueryInfoKey(key)[1])]
    except (FileNotFoundError, PermissionError):
        return []


def folder_entries(folder, pattern="*"):
    try:
        return {str(path) for path in folder.glob(pattern)}
    except OSError:
        return set()


def stored_path(root=SCOPE_ROOT, environment=ENVIRONMENT_KEY):
    """A PATH, by default the scope's, exactly as stored: (text, registry type), or None."""
    try:
        with open_key(root, environment) as key:
            return winreg.QueryValueEx(key, "Path")
    except FileNotFoundError:
        return None


def snapshot():
    """Every place the install can touch, as a set of paths. Equal before and after, or something was left."""
    found = set()
    for programs in {PROGRAMS, X86_PROGRAMS}:
        found |= folder_entries(programs)
        found |= folder_entries(programs / NAME, "**/*")
    for start_menu in {START_MENU, USER_START_MENU}:
        found |= folder_entries(start_menu, "**/*")
    found |= folder_entries(ICON_CACHE)
    found |= folder_entries(MSI_CACHE)
    hkcu, hklm = winreg.HKEY_CURRENT_USER, winreg.HKEY_LOCAL_MACHINE
    found.add(f"PATH {comparable_path(stored_path())}")
    associations = r"Software\Classes\SystemFileAssociations"
    current_version = r"Software\Microsoft\Windows\CurrentVersion"
    for root, label in ((hkcu, "HKCU"), (hklm, "HKLM")):
        key = current_version + r"\PreviewHandlers"
        found |= {f"{label}\\{key} value {name}" for name in value_names(root, key)}
        found |= {f"{label}\\{current_version}\\{name}" for name in subkeys(root, current_version)
                  if name in ("PreviewHandlers", "PropertySystem")}   # Windows adds others by itself
    # Only ours: other services can come and go by themselves.
    services = r"SYSTEM\CurrentControlSet\Services"
    found |= {f"HKLM\\{services}\\{name}" for name in subkeys(hklm, services) if name.startswith(SERVICE)}
    for path in ["Software", SETTINGS_KEY, r"Software\Classes", "Software\\Classes\\" + EXTENSION,
                 "Software\\Classes\\" + EXTENSION + r"\ShellEx", r"Software\Classes\CLSID",
                 associations, associations + "\\" + EXTENSION, current_version + r"\PropertySystem\PropertyHandlers",
                 "Software\\Classes\\" + PROGRAM_ID, r"Software\winstaller", r"Software\winstaller" + "\\" + PRODUCT_ID, UNINSTALL_KEY,
                 INSTALLER_KEY, *(INSTALLER_KEY + "\\" + name for name in
                                  ("Products", "Features", "UpgradeCodes", "Components", "Assignments"))]:
        found |= {f"HKCU\\{path}\\{name}" for name in subkeys(hkcu, path)}
        if MACHINE:
            found |= {f"HKLM\\{path}\\{name}" for name in subkeys(hklm, path)}
            # Where the registry values of an x86 app end up.
            x86 = path.replace("Software", r"Software\WOW6432Node", 1)
            found |= {f"HKLM\\{x86}\\{name}" for name in subkeys(hklm, x86)}
    found.discard(r"HKCU\Software\RegisteredApplications")   # Windows makes it for a new user
    # Windows makes these empty containers itself when they are missing.
    found.discard(str(MSI_CACHE / "$PatchCache$"))
    common = USER_PROGRAMS / "Common"
    if not folder_entries(common):
        found.discard(str(common))
    if MACHINE:
        # test_upgrades.py scope also installs for the user.
        found.add(f"user's PATH {comparable_path(stored_path(hkcu, 'Environment'))}")
        found |= folder_entries(USER_PROGRAMS, NAME + "*")
        for kind in ("Products", "Features", "UpgradeCodes"):
            path = r"Software\Classes\Installer" + "\\" + kind
            found |= {f"HKLM\\{path}\\{name}" for name in subkeys(hklm, path)}
        # Windows Installer's own containers: on a new Windows, the first machine-wide install creates the one and the
        # uninstall removes the other. What they hold for a product is compared, here and above.
        found.discard(r"HKLM\Software\Classes\Installer")
        found |= folder_entries(MSI_CACHE / "$PatchCache$" / "Managed")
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


def service(name=SERVICE):
    """What Windows says about the service, or None."""
    script = ("$s = Get-CimInstance Win32_Service -Filter \"Name='" + name + "'\"; if ($s) { $s | Select-Object DisplayName, "
              "State, StartMode, StartName, PathName, ProcessId | ConvertTo-Json }")
    result = subprocess.run(["powershell", "-NoProfile", "-NonInteractive", "-Command", script], capture_output=True, text=True,
                            timeout=120)
    return json.loads(result.stdout) if result.stdout.strip() else None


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


def installed_icon(product_code):
    """The contents of the icon Installed Apps shows for an MSI, or a message."""
    # Windows Installer keeps the path itself; it writes no DisplayIcon value to the Uninstall key.
    path = ctypes.create_unicode_buffer(1024)
    size = ctypes.c_ulong(len(path))
    result = ctypes.windll.msi.MsiGetProductInfoW(product_code, "ProductIcon", path, ctypes.byref(size))
    if result != 0 or not path.value:
        return f"no icon registered, result {result}"
    try:
        return Path(os.path.expandvars(path.value)).read_bytes()
    except OSError as error:
        return str(error)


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


def open_document(path):
    """Opens a file the way a double-click does. In a new process, because the shell caches what opens what."""
    subprocess.run([sys.executable, "-X", "utf8", "-c", "import os, sys; os.startfile(sys.argv[1])", str(path)], timeout=60)


def opened_with(path):
    """What the test product's program got when Windows opened this document: see testapp/main.cpp."""
    received = path.with_name(path.name + ".opened")
    received.unlink(missing_ok=True)
    path.write_bytes(b"test")
    open_document(path)
    for _ in range(100):
        if received.exists() and received.read_bytes().endswith(b"\n"):
            return received.read_text(encoding="utf-8").splitlines()
        time.sleep(0.1)
    return ["the program didn't start"]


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


    def msiexec_with_ui(self, name, msi):
        """Installs with reduced UI, which runs InstallUISequence. Messages are recorded, never shown."""
        self.count_ += 1
        log = self.folder_ / f"{self.count_}-{name}.log"
        self.last_log = log
        # In a process of its own: the UI settings belong to a process, and a hang can be ended.
        script = """
import ctypes, sys
msi = ctypes.WinDLL("msi")
handler = ctypes.WINFUNCTYPE(ctypes.c_int, ctypes.c_void_p, ctypes.c_uint, ctypes.c_wchar_p)
messages = []
def on_message(context, kind, text):
    if kind >> 24 in (0, 1, 2, 3):   # fatal exit, error, warning, user
        messages.append(text or "")
        return 1                     # OK
    return 0
callback = handler(on_message)
msi.MsiSetExternalUIW.argtypes = [handler, ctypes.c_uint, ctypes.c_void_p]
msi.MsiSetExternalUIW(callback, 0xF, None)
msi.MsiSetInternalUI(4, None)        # INSTALLUILEVEL_REDUCED
msi.MsiEnableLogW(0x1FFF, sys.argv[2], 0)
code = msi.MsiInstallProductW(sys.argv[1], "REBOOT=ReallySuppress")
print("\\n".join(messages))
sys.exit(0 if code == 0 else 1 if code == 1603 else 2)
"""
        try:
            result = subprocess.run([sys.executable, "-X", "utf8", "-c", script, str(msi), str(log)],
                                    capture_output=True, text=True, encoding="utf-8", timeout=120)
        except subprocess.TimeoutExpired:
            print(f"  install with UI {name}: still running after 2 minutes, ended; log {log}")
            return None, ""
        code = {0: 0, 1: 1603}.get(result.returncode, result.returncode)
        print(f"  install with UI {name}: exit code {code}, log {log}")
        return code, result.stdout + result.stderr


def app_exe(build_dir, version):
    return build_dir / "tests/install/testapp" / version / EXE_NAME


def icon_contents(version):
    """A 16x16 icon in one colour; another one for each version, so that an upgrade must replace it."""
    colour = bytes([*(int(part) * 100 % 256 for part in version.split(".")), 255])
    bitmap = struct.pack("<IiiHHIIiiII", 40, 16, 32, 1, 32, 0, 0, 0, 0, 0, 0) + colour * 256 + bytes(64)
    return struct.pack("<HHH", 0, 1, 1) + struct.pack("<BBBBHHII", 16, 16, 0, 0, 1, 32, len(bitmap), 22) + bitmap


def build(build_dir, folder, version, name=NAME, exe=None, label="", scope="machine" if MACHINE else "user",
          programs=None, more=None):
    """`label` goes into the MSI's file name, to keep packages apart. `programs` are more files to ship, {path: source},
    and `more` is added to the config."""
    stage = folder / "stage" / (version + label)
    if stage.exists():
        shutil.rmtree(stage)
    for path, contents in {**DATA_FILES, "lib/symbols.pdb": b"not shipped"}.items():
        (stage / path).parent.mkdir(parents=True, exist_ok=True)
        (stage / path).write_bytes(contents)
    (stage / EXE_PATH).parent.mkdir()
    shutil.copy(exe or app_exe(build_dir, version), stage / EXE_PATH)

    for path, source in (programs or {}).items():
        (stage / path).parent.mkdir(parents=True, exist_ok=True)
        shutil.copy(source, stage / path)

    program = EXE_PATH.as_posix()
    (folder / f"{version}.ico").write_bytes(icon_contents(version))
    config = folder / f"{version}{label}.json5"
    config.write_text(json.dumps({
        "id": PRODUCT_ID, "name": name, "version": version, "publisher": PUBLISHER,
        "scope": scope, "icon": f"{version}.ico",
        "source": f"stage/{version}{label}", "exclude": ["**/*.pdb"],
        "shortcuts": [{"name": name, "target": program}],
        "fileTypes": [{"ext": EXTENSION, "name": "winstaller {Test} [Document]", "open": program}],
        "path": ["bin"],
        "registry": [{"key": SETTINGS_KEY, "name": "Program", "value": "{app}/bin/" + EXE_NAME},
                     {"key": SETTINGS_KEY, "name": "Literal", "value": "#[a]{b}"}],
        **(more or {}),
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
    icon = installed_icon(apps[0][2]) if apps else "not installed"
    check(f"Installed Apps has the icon of {version}", icon == icon_contents(version),
          icon if isinstance(icon, str) else "another icon")

    description = value(SCOPE_ROOT, "Software\\Classes\\" + PROGRAM_ID, "")
    check("the file type has its name", description == "winstaller {Test} [Document]", str(description))
    program = associated_program()
    check("the file type opens the exe", program.lower() == str(exe).lower(), program)
    with tempfile.TemporaryDirectory(prefix="winstaller documents ") as documents:
        for document in ("plain", "my big report", "g\u0119\u015b \u65e5\u672c & 100% %TEMP% (1)"):
            path = Path(documents).resolve() / (document + EXTENSION)
            arguments = opened_with(path)
            check(f"opening {ascii(path.name)} gives the program its full path", arguments == [str(path)], ascii(arguments))
    # {app} keeps the '/' that follows later names, as written in the config.
    setting = value(SCOPE_ROOT, SETTINGS_KEY, "Program") or ""
    check("the registry value points at the exe", Path(setting) == exe, setting)
    literal = value(SCOPE_ROOT, SETTINGS_KEY, "Literal")
    check("special characters arrive unchanged", literal == "#[a]{b}", str(literal))
    entries = (stored_path() or ("", 0))[0].split(";")
    check("PATH has the bin folder once", entries.count(str(exe.parent)) == 1, str(entries[-3:]))


def build_versions(build_dir, folder):
    return build(build_dir, folder, "1.0.0"), build(build_dir, folder, "1.1.0")


def run_test(description, steps, build_packages=build_versions, known_leftovers=frozenset()):
    """Checks the machine is clean, runs steps(session, old_msi, new_msi), then always uninstalls and compares.

    `known_leftovers` are snapshot() entries that may stay: only for a limit listed in docs/plan.md.
    """
    PARSER.description = description + " Changes this machine while it runs."
    options = PARSER.parse_args()
    build_dir = options.build_dir.resolve()

    elevated = bool(ctypes.windll.shell32.IsUserAnAdmin())
    if MACHINE and not options.in_vm:
        sys.exit("--scope machine changes the machine for every user: run it in a virtual machine, with --in-vm.")
    if MACHINE and not elevated:
        sys.exit("Run --scope machine elevated.")
    if not MACHINE and elevated:
        sys.exit("Run this without elevation: it checks that the package needs none.")
    # Exact names: something else may own these, and the test must not touch it.
    if related_products() or installed_apps() or SHORTCUT.exists() or any(
            (programs / NAME).exists() for programs in (PROGRAMS, X86_PROGRAMS)):
        sys.exit(f"{NAME} is already on this machine, whole or in part. Nothing was changed.")

    if NAME.lower() in (stored_path() or ("", 0))[0].lower():
        sys.exit(f"The PATH already has a {NAME} folder. Nothing was changed.")

    folder = options.work_dir.resolve() if options.work_dir else build_dir / "install-test"
    folder.mkdir(parents=True, exist_ok=True)
    old_msi, new_msi = build_packages(build_dir, folder)
    session = Session(folder)
    (folder / "path-before.json").write_text(json.dumps(stored_path()), encoding="utf-8")
    before = snapshot()

    try:
        steps(session, old_msi, new_msi)
    finally:
        print("Uninstall")
        for code in related_products():
            check("uninstalls", session.msiexec("uninstall", "/x", code) == 0)
        check("Windows Installer knows no version", not related_products(), str(related_products()))
        after = snapshot()
        for path in sorted((after - before) & known_leftovers):
            print(f"  left behind, a known limit: {path}")
        after -= known_leftovers - before
        for path in sorted(after - before):
            print(f"  left behind: {path}")
        for path in sorted(before - after):
            print(f"  gone, but was there before the test: {path}")
        check("nothing left behind, nothing else removed", after == before)

    print(f"{len(failures)} failed" if failures else "All passed")
    return 1 if failures else 0
