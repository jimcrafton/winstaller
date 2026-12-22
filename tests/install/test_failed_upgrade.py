"""Install test: an upgrade that fails halfway must leave the old version installed and working.

CHANGES THIS MACHINE while it runs; see harness.py.

    python tests/install/test_failed_upgrade.py [--build-dir out/ninja/ninja-debug]
"""

import re
import sys

from harness import check, check_installed, related_products, run_test


def damaged_copy(msi):
    """The same MSI with some of the cabinet's compressed data changed, so copying the files fails."""
    data = bytearray(msi.read_bytes())
    cabinets = [match.start() for match in re.finditer(rb"MSCF\0\0\0\0", data)]
    if len(cabinets) != 1:
        sys.exit(f"Expected one cabinet in {msi}, found {len(cabinets)}")
    # Past the cabinet's headers, and inside the first 512-byte sector of the stream.
    for index in range(cabinets[0] + 200, cabinets[0] + 300):
        data[index] ^= 0xFF
    copy = msi.with_name(msi.stem + "-damaged.msi")
    copy.write_bytes(data)
    return copy


def file_operations(log):
    """What a verbose log says was really done to files, in order: FileRemove, FileCopy."""
    # Not "Action start ... InstallFiles": removing the old version logs that too.
    text = log.read_bytes().decode("utf-16", errors="replace")
    return re.findall(r"Executing op: (FileRemove|FileCopy)\(", text)


def run_steps(session, old_msi, new_msi):
    print("Install 1.0.0")
    check("installs", session.msiexec("install-1.0.0", "/i", old_msi) == 0)
    check_installed("1.0.0")
    installed = related_products()

    print("Upgrade to a damaged 1.1.0")
    code = session.msiexec("failed-upgrade", "/i", damaged_copy(new_msi))
    check("the upgrade fails", code == 1603, f"exit code {code}")
    operations = file_operations(session.last_log)
    print(f"  log: {operations}")
    # Without this, a package rejected before it changed anything would pass too.
    check("it failed while copying, before anything of the old version was removed",
          operations[:1] == ["FileCopy"], str(operations))
    check("the same 1.0.0 is still installed", related_products() == installed, str(related_products()))
    check_installed("1.0.0")

    print("Upgrade to the good 1.1.0")
    check("upgrades", session.msiexec("upgrade-1.1.0", "/i", new_msi) == 0)
    check_installed("1.1.0")


if __name__ == "__main__":
    sys.exit(run_test("Failed upgrade test.", run_steps))
