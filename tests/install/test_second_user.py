"""Install test: another administrator uses, repairs and uninstalls what the first one installed for everyone.

A shortcut's key path must be in HKEY_CURRENT_USER (ICE43), which only the installing user has. This shows what that
means for the others. --scope machine only.

CHANGES THIS MACHINE while it runs; see harness.py. It also creates an administrator account, winstallertest2, and
leaves it: use a virtual machine you throw away.

    python tests/install/test_second_user.py --scope machine --in-vm
"""

import json
import secrets
import subprocess
import sys
import time
import winreg
from pathlib import Path

from harness import (EXE_PATH, INSTALL_FOLDER, MACHINE, NAME, PRODUCT_ID, SHORTCUT, associated_program, check,
                     check_installed, exe_output, open_key, related_products, run_test, shortcut_target, subkeys)

USER = "winstallertest2"
TASK = "winstallertest second user"
MARKERS_KEY = r"Software\winstaller" + "\\" + PRODUCT_ID
# The uninstall removes a shortcut's key path only for the user who runs it: a known limit, see Scope in docs/plan.md.
KNOWN_LEFTOVERS = frozenset({r"HKCU\Software\winstaller", "HKCU\\" + MARKERS_KEY})


def see_and_repair(folder):
    """Runs as the second user: what they see, and a repair of the deleted exe."""
    seen = {"exe": exe_output(shortcut_target()), "opens": associated_program()}
    (INSTALL_FOLDER / EXE_PATH).unlink()
    seen["repair"] = [msiexec("/fomus", code, folder / "second-user-repair.log") for code in related_products()]
    seen["exe after repair"] = exe_output(shortcut_target())
    return seen


def uninstall(folder):
    """Runs as the second user."""
    codes = [msiexec("/x", code, folder / "second-user-uninstall.log") for code in related_products()]
    return {"uninstall": codes, "own markers": subkeys(winreg.HKEY_CURRENT_USER, r"Software\winstaller")}


def msiexec(action, code, log):
    return subprocess.run(["msiexec", action, code, "/qn", "/norestart", "/l*v", str(log)], timeout=300).returncode


PARTS = {"see_and_repair": see_and_repair, "uninstall": uninstall}


def own_markers():
    """The names of the values in this user's marker key; empty if there is none."""
    try:
        with open_key(winreg.HKEY_CURRENT_USER, MARKERS_KEY) as key:
            return [winreg.EnumValue(key, index)[0] for index in range(winreg.QueryInfoKey(key)[1])]
    except FileNotFoundError:
        return []


def schtasks(*arguments):
    result = subprocess.run(["schtasks", *arguments], capture_output=True, text=True)
    if result.returncode != 0:
        sys.exit(f"schtasks {arguments[0]} failed: {result.stderr.strip()}")


def as_second_user(part, password, folder):
    """Runs one of PARTS as the second user, elevated, and returns its result."""
    answer = folder / f"second-user-{part}.json"
    answer.unlink(missing_ok=True)
    # A file, because a task's command line holds at most 261 characters.
    script = folder / f"second-user-{part}.cmd"
    script.write_text(f'"{sys.executable}" -B -X utf8 "{Path(__file__).resolve()}" --scope machine --part {part} "{folder}" '
                      f'> "{folder}\\second-user-{part}.txt" 2>&1\n', encoding="utf-8")
    schtasks("/create", "/f", "/tn", TASK, "/tr", f'"{script}"', "/sc", "once", "/st", "00:00", "/ru", USER,
             "/rp", password, "/rl", "highest")
    schtasks("/run", "/tn", TASK)
    end = time.monotonic() + 300
    while not answer.exists() and time.monotonic() < end:
        time.sleep(1)
    schtasks("/delete", "/f", "/tn", TASK)
    if not answer.exists():
        check(f"the second user's part finishes: {part}", False, f"see second-user-{part}.txt")
        return {}
    return json.loads(answer.read_text(encoding="utf-8"))


def run_steps(session, old_msi, new_msi):
    folder = old_msi.parent
    print("Install 1.0.0 as the first user")
    check("installs", session.msiexec("install-1.0.0", "/i", old_msi) == 0)
    check_installed("1.0.0")

    password = "Aa1!" + secrets.token_hex(5)   # at most 14 characters, or "net user" asks a question
    subprocess.run(["net", "user", USER, password, "/add"], check=True, stdout=subprocess.DEVNULL)
    # By its fixed SID: the group's name depends on Windows' language.
    subprocess.run(["powershell", "-NoProfile", "-NonInteractive", "-Command",
                    f"Add-LocalGroupMember -SID S-1-5-32-544 -Member {USER}"], check=True)

    print("Use and repair as the second user")
    seen = as_second_user("see_and_repair", password, folder)
    exe = str(INSTALL_FOLDER / EXE_PATH).lower()
    check("their shortcut starts the exe", seen.get("exe") == "1.0.0", str(seen))
    check("their file type opens the exe", seen.get("opens", "").lower() == exe, str(seen))
    check("their repair works", seen.get("repair") == [0] and seen.get("exe after repair") == "1.0.0", str(seen))
    check_installed("1.0.0")

    print("Uninstall as the second user")
    result = as_second_user("uninstall", password, folder)
    check("uninstalls", result.get("uninstall") == [0], str(result))
    check("nothing left in their registry", result.get("own markers") == [], str(result))
    check("the shortcut is gone", not SHORTCUT.exists())
    markers = own_markers()
    check("the first user keeps at most the shortcut's marker",
          set(markers) <= {f"shortcut:startMenu/{NAME}.lnk"} and not subkeys(winreg.HKEY_CURRENT_USER, MARKERS_KEY),
          str(markers))
    # run_test now compares the rest of the first user's registry and everything shared.


if __name__ == "__main__":
    if not MACHINE:
        sys.exit("This test is for --scope machine only.")
    if "--part" in sys.argv:
        part, work = sys.argv[sys.argv.index("--part") + 1:][:2]
        result = PARTS[part](Path(work))
        unfinished = Path(work) / f"second-user-{part}.tmp"
        unfinished.write_text(json.dumps(result), encoding="utf-8")
        unfinished.replace(Path(work) / f"second-user-{part}.json")
        sys.exit(0)
    # Names, not contents: an account that exists is someone's.
    if subprocess.run(["net", "user", USER], capture_output=True).returncode == 0:
        sys.exit(f"The account {USER} already exists. Nothing was changed.")
    sys.exit(run_test("Second user test.", run_steps, known_leftovers=KNOWN_LEFTOVERS))
