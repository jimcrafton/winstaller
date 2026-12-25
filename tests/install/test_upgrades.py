"""Install test: upgrades where the old and the new version are related in an unusual way.

CHANGES THIS MACHINE while it runs; see harness.py. One case per run, so that a failure in one can't affect the other:

    python tests/install/test_upgrades.py architecture|name|rebuild|lower-file-version|scope [--build-dir out/ninja/ninja-debug]

The scope case needs --scope machine.
"""

import struct
import sys

from harness import (EXE_NAME, EXE_PATH, MACHINE, NAME, PROGRAMS, START_MENU, USER_PROGRAMS, X86_PROGRAMS, app_exe, build, check, check_installed, exe_output,
                      installed_apps, related_products, run_test, stored_path)

NEW_NAME = NAME + " Renamed"


def x86_copy(exe, folder):
    """The exe marked as x86. It can't run, but winstaller and Windows Installer treat it as an x86 file."""
    data = bytearray(exe.read_bytes())
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    struct.pack_into("<H", data, pe + 4, 0x014C)
    folder.mkdir(exist_ok=True)
    copy = folder / EXE_NAME
    copy.write_bytes(data)
    return copy


def architecture_packages(build_dir, folder):
    x86 = x86_copy(app_exe(build_dir, "1.0.0"), folder / "x86")
    return (build(build_dir, folder, "1.0.0", exe=x86, label="-x86"),
            build(build_dir, folder, "1.1.0", label="-x64"))


def architecture_steps(session, old_msi, new_msi):
    print("Install 1.0.0 for x86")
    check("installs", session.msiexec("install-x86", "/i", old_msi) == 0)
    check("the x86 exe is installed", (X86_PROGRAMS / NAME / EXE_PATH).exists())

    print("Upgrade to 1.1.0 for x64")
    check("upgrades", session.msiexec("upgrade-x64", "/i", new_msi) == 0)
    check("Windows Installer knows one version", len(related_products()) == 1, str(related_products()))
    check_installed("1.1.0")
    if X86_PROGRAMS != PROGRAMS:
        check("the x86 folder is gone", not (X86_PROGRAMS / NAME).exists())
        old_entry = str(X86_PROGRAMS / NAME).lower()
        check("the x86 folder is gone from PATH", old_entry not in (stored_path() or ("", 0))[0].lower())


def name_packages(build_dir, folder):
    return (build(build_dir, folder, "1.0.0", label="-old-name"),
            build(build_dir, folder, "1.1.0", name=NEW_NAME, label="-new-name"))


def name_steps(session, old_msi, new_msi):
    print("Install 1.0.0")
    check("installs", session.msiexec("install-old-name", "/i", old_msi) == 0)
    check_installed("1.0.0")

    print(f"Upgrade to 1.1.0, now called {NEW_NAME}")
    check("upgrades", session.msiexec("upgrade-new-name", "/i", new_msi) == 0)
    check("Windows Installer knows one version", len(related_products()) == 1, str(related_products()))
    check_installed("1.1.0", NEW_NAME)
    check("the old folder is gone", not (PROGRAMS / NAME).exists())
    check("the old shortcut is gone", not (START_MENU / (NAME + ".lnk")).exists())
    check("the old name is gone from Installed Apps", not installed_apps(NAME))


def rebuild_packages(build_dir, folder):
    # The same version resource, different contents.
    changed = folder / "rebuild" / EXE_NAME
    changed.parent.mkdir(exist_ok=True)
    changed.write_bytes(app_exe(build_dir, "1.0.0").read_bytes() + b"second build")
    return (build(build_dir, folder, "1.0.0", label="-first-build"),
            build(build_dir, folder, "1.0.0", exe=changed, label="-second-build"))


def rebuild_steps(session, old_msi, new_msi):
    print("Install 1.0.0")
    check("installs", session.msiexec("install-first-build", "/i", old_msi) == 0)
    check_installed("1.0.0")

    print("Install another build of 1.0.0")
    check("installs", session.msiexec("install-second-build", "/i", new_msi) == 0)
    check("Windows Installer knows one version", len(related_products()) == 1, str(related_products()))
    check_installed("1.0.0")
    check("the exe is the second build", (PROGRAMS / NAME / EXE_PATH).read_bytes().endswith(b"second build"))


def lower_file_version_packages(build_dir, folder):
    return (build(build_dir, folder, "1.0.0", exe=app_exe(build_dir, "1.1.0"), label="-higher-file"),
            build(build_dir, folder, "1.1.0", exe=app_exe(build_dir, "1.0.0"), label="-lower-file"))


def lower_file_version_steps(session, old_msi, new_msi):
    exe = PROGRAMS / NAME / EXE_PATH
    print("Install product 1.0.0, which ships an exe with file version 1.1.0")
    check("installs", session.msiexec("install-higher-file", "/i", old_msi) == 0)
    check("the exe is 1.1.0", exe_output(exe) == "1.1.0", exe_output(exe))

    print("Upgrade to product 1.1.0, which ships an exe with file version 1.0.0")
    check("upgrades", session.msiexec("upgrade-lower-file", "/i", new_msi) == 0)
    check("Windows Installer knows one version", len(related_products()) == 1, str(related_products()))
    check("the exe is the one from the new release", exe_output(exe) == "1.0.0", exe_output(exe))
    check("Installed Apps shows 1.1.0", [app[0] for app in installed_apps()] == ["1.1.0"], str(installed_apps()))


def scope_packages(build_dir, folder):
    return (build(build_dir, folder, "1.0.0", label="-user", scope="user"),
            build(build_dir, folder, "1.1.0", label="-machine", scope="machine"))


def scope_steps(session, old_msi, new_msi):
    """`winstaller diff` says that both stay installed. If this fails, its message is wrong."""
    print("Install 1.0.0 for the user")
    check("installs", session.msiexec("install-user", "/i", old_msi) == 0)
    user_exe = USER_PROGRAMS / NAME / EXE_PATH
    check("it is in the user's folder", exe_output(user_exe) == "1.0.0", exe_output(user_exe))

    print("Install 1.1.0 for everyone")
    check("installs", session.msiexec("install-machine", "/i", new_msi) == 0)
    machine_exe = PROGRAMS / NAME / EXE_PATH
    check("it is in Program Files", exe_output(machine_exe) == "1.1.0", exe_output(machine_exe))
    check("the user's version is still there", exe_output(user_exe) == "1.0.0", exe_output(user_exe))
    check("Installed Apps shows both", [app[0] for app in installed_apps()] == ["1.0.0", "1.1.0"], str(installed_apps()))


CASES = {
    "architecture": (architecture_steps, architecture_packages),
    "name": (name_steps, name_packages),
    "rebuild": (rebuild_steps, rebuild_packages),
    "lower-file-version": (lower_file_version_steps, lower_file_version_packages),
    "scope": (scope_steps, scope_packages),
}

if __name__ == "__main__":
    case = sys.argv.pop(1) if len(sys.argv) > 1 else ""
    if case not in CASES:
        sys.exit(__doc__)
    if case == "scope" and not MACHINE:
        sys.exit("The scope case also installs for everyone: it needs --scope machine, in a virtual machine.")
    if (PROGRAMS / NEW_NAME).exists() or installed_apps(NEW_NAME) or (START_MENU / (NEW_NAME + ".lnk")).exists():
        sys.exit(f"{NEW_NAME} is already on this machine, whole or in part. Nothing was changed.")
    sys.exit(run_test(f"Changed {case} test.", *CASES[case]))
