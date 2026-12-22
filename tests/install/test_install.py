"""Install test: install, upgrade, install an older version, repair, uninstall. See harness.py before running it.

    python tests/install/test_install.py [--build-dir out/ninja/ninja-debug]
"""

import sys

from harness import EXE_PATH, INSTALL_FOLDER, MACHINE, NAME, check, check_installed, related_products, run_test


def run_steps(session, old_msi, new_msi):
    print("Install 1.0.0")
    check("installs" if MACHINE else "installs without elevation", session.msiexec("install-1.0.0", "/i", old_msi) == 0)
    check_installed("1.0.0")

    print("Upgrade to 1.1.0")
    check("upgrades", session.msiexec("upgrade-1.1.0", "/i", new_msi) == 0)
    check_installed("1.1.0")
    check("Windows Installer knows one version", len(related_products()) == 1, str(related_products()))
    current = related_products()

    print("Install 1.0.0 over 1.1.0")
    code = session.msiexec("downgrade-1.0.0", "/i", old_msi)
    check("the older version is refused", code == 1603, f"exit code {code}")
    message = f"A newer version of {NAME} is already installed"
    check("the message says why", message in session.last_log.read_bytes().decode("utf-16", errors="replace"))
    check("the same 1.1.0 is still installed", related_products() == current, str(related_products()))
    check_installed("1.1.0")

    print("Install 1.0.0 over 1.1.0, with the installer's UI")
    code, shown = session.msiexec_with_ui("downgrade-with-ui", old_msi)
    check("the older version is refused", code == 1603, f"exit code {code}")
    check("the message is shown", message in shown, shown)
    log = session.last_log.read_bytes().decode("utf-16", errors="replace") if session.last_log.exists() else ""
    # Without this, a refusal from the execute sequence would pass too.
    check("the UI sequence refused it", "Doing action: LaunchConditions" in log and
          "Doing action: ExecuteAction" not in log)
    check("the same 1.1.0 is still installed", related_products() == current, str(related_products()))

    print("Repair after deleting the exe")
    (INSTALL_FOLDER / EXE_PATH).unlink()
    for code in related_products():
        check("repairs", session.msiexec("repair", "/fomus", code) == 0)
    check_installed("1.1.0")


if __name__ == "__main__":
    sys.exit(run_test("Install test.", run_steps))
