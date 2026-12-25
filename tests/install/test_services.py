"""Install test: a service through install, repair, upgrades and uninstall. Only in a virtual machine, see harness.py.

    python tests/install/test_services.py upgrade|failed-upgrade|product-name|moved|renamed --scope machine --in-vm

"moved" and "renamed" check what `winstaller diff` says about a service whose exe or name changed alone.
"""

import subprocess
import sys

from harness import (MACHINE, NAME, PROGRAMS, SERVICE, build, check, exe_output, related_products, run_test, service)
from test_failed_upgrade import damaged_copy, file_operations

SERVICE_EXE = "service/winstallertestservice.exe"
SERVICES_KEY = r"HKLM\SYSTEM\CurrentControlSet\Services"
NEW_NAME = NAME + " Renamed"


def check_service(version, folder=PROGRAMS / NAME, name=SERVICE, exe=SERVICE_EXE, display="winstaller [Test] Service",
                  account="LocalService", mode="Auto", state="Running"):
    """Returns the service's process id."""
    found = service(name)
    if found is None:
        check(f"the service {name} exists", False)
        return 0
    path = folder / exe
    check(f"the service {name} is {state.lower()}", found["State"] == state, str(found))
    check("its settings are the config's", (found["DisplayName"], found["StartMode"], found["StartName"].split("\\")[-1].lower())
          == (display, mode, account.lower()), str(found))
    check("it runs the installed exe", found["PathName"].strip('"').lower() == str(path).lower(), found["PathName"])
    check(f"the service's exe is {version}", exe_output(path) == version, exe_output(path))
    return found["ProcessId"]


def package(build_dir, folder, version, label="", name=NAME, exe=SERVICE_EXE, **settings):
    entry = {"name": SERVICE, "display": "winstaller [Test] Service", "exe": exe, **settings}
    source = build_dir / "tests/install/testapp" / version / "winstallertestservice.exe"
    return build(build_dir, folder, version, name=name, label="-service" + label, programs={exe: source}, more={"services": [entry]})


def two_packages(old=None, new=None):
    return lambda build_dir, folder: (package(build_dir, folder, "1.0.0", **(old or {})), package(build_dir, folder, "1.1.0", **(new or {})))


def install(session, msi, name="install"):
    check("installs", session.msiexec(name, "/i", msi) == 0)
    check("Windows Installer knows one version", len(related_products()) == 1, str(related_products()))


def upgrade_steps(session, old_msi, new_msi):
    print("Install 1.0.0")
    install(session, old_msi)
    first = check_service("1.0.0")

    print("Upgrade to 1.1.0, with another account and display name")
    install(session, new_msi, "upgrade")
    second = check_service("1.1.0", account="NetworkService", display="Another name")
    check("it was started again", first != second and second != 0, f"{first} {second}")

    print("Repair a stopped service without its exe")
    subprocess.run(["sc", "stop", SERVICE], stdout=subprocess.DEVNULL)
    exe = PROGRAMS / NAME / SERVICE_EXE
    for _ in range(50):
        try:
            exe.unlink(missing_ok=True)
            break
        except PermissionError:
            subprocess.run(["ping", "-n", "2", "127.0.0.1"], stdout=subprocess.DEVNULL)
    check("the exe is gone before the repair", not exe.exists())
    for code in related_products():
        check("repairs", session.msiexec("repair", "/fomus", code) == 0)
    check_service("1.1.0", account="NetworkService", display="Another name")


def failed_upgrade_steps(session, old_msi, new_msi):
    print("Install 1.0.0")
    install(session, old_msi)
    check_service("1.0.0")
    print("Upgrade to a damaged 1.1.0")
    code = session.msiexec("failed-upgrade", "/i", damaged_copy(new_msi))
    check("the upgrade fails", code == 1603, f"exit code {code}")
    check("it failed while copying", file_operations(session.last_log)[:1] == ["FileCopy"])
    check_service("1.0.0")


def product_name_steps(session, old_msi, new_msi):
    print("Install 1.0.0")
    install(session, old_msi)
    check_service("1.0.0")
    print(f"Upgrade to 1.1.0, now called {NEW_NAME}")
    install(session, new_msi, "upgrade")
    check_service("1.1.0", folder=PROGRAMS / NEW_NAME)
    check("the old folder is gone", not (PROGRAMS / NAME).exists())


def moved_steps(session, old_msi, new_msi):
    """`diff` says the upgrade deletes the service. If this fails, its message is wrong."""
    print("Install 1.0.0")
    install(session, old_msi)
    check_service("1.0.0")
    print("Upgrade to 1.1.0, with the same service in another exe")
    install(session, new_msi, "upgrade")
    check("the service is gone", service() is None, str(service()))


def renamed_steps(session, old_msi, new_msi):
    """`diff` says the upgrade leaves the old service behind. If this fails, its message is wrong."""
    print("Install 1.0.0")
    install(session, old_msi)
    check_service("1.0.0", name=SERVICE + "Old", mode="Manual", state="Stopped")
    print("Upgrade to 1.1.0, with another service name for the same exe")
    install(session, new_msi, "upgrade")
    check_service("1.1.0")
    check("the old service is still there", service(SERVICE + "Old") is not None)


CASES = {
    "upgrade": (upgrade_steps, two_packages(new={"account": "NetworkService", "display": "Another name"})),
    "failed-upgrade": (failed_upgrade_steps, two_packages()),
    "product-name": (product_name_steps, two_packages(new={"name": NEW_NAME})),
    "moved": (moved_steps, two_packages(new={"exe": "service2/winstallertestservice.exe"})),
    # Not started: a running service would also lock its exe.
    "renamed": (renamed_steps, lambda build_dir, folder: (
        build(build_dir, folder, "1.0.0", label="-service-old-name",
              programs={SERVICE_EXE: build_dir / "tests/install/testapp/1.0.0/winstallertestservice.exe"},
              more={"services": [{"name": SERVICE + "Old", "display": "winstaller [Test] Service", "exe": SERVICE_EXE,
                                  "start": "manual"}]}),
        package(build_dir, folder, "1.1.0")), {SERVICES_KEY + "\\" + SERVICE + "Old"}),
}

if __name__ == "__main__":
    case = sys.argv.pop(1) if len(sys.argv) > 1 else ""
    if case not in CASES or not MACHINE:
        sys.exit(__doc__)
    sys.exit(run_test(f"Service {case} test.", *CASES[case]))
