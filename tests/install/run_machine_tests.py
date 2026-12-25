"""Runs every install test in machine scope, one after another. Only for a virtual machine you throw away.

    python tests/install/run_machine_tests.py --in-vm --results <folder> [--build-dir <folder>]

Run it elevated. sandbox.py starts it in Windows Sandbox. Each test's output goes to <results>/<test>.txt and its
logs to <results>/<test>/; summary.txt is written last.
"""

import argparse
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
         ["test_second_user.py"]]


def main():
    parser = argparse.ArgumentParser(description="Every install test in machine scope.")
    parser.add_argument("--in-vm", action="store_true", required=True)
    parser.add_argument("--results", type=Path, required=True)
    parser.add_argument("--build-dir", type=Path, default=HERE.parents[1] / "out/ninja/ninja-debug")
    options = parser.parse_args()
    options.results.mkdir(parents=True, exist_ok=True)

    summary = []
    for test in TESTS:
        name = "-".join(test).replace(".py", "")
        # On the local disk: the Windows Installer service may not reach a folder shared with the host.
        work = Path(tempfile.mkdtemp(prefix="winstaller-test-"))
        command = [sys.executable, "-B", "-X", "utf8", str(HERE / test[0]), *test[1:], "--scope", "machine", "--in-vm",
                   "--build-dir", str(options.build_dir), "--work-dir", str(work)]
        output = options.results / f"{name}.txt"
        with output.open("w", encoding="utf-8") as file:
            code = subprocess.run(command, stdout=file, stderr=subprocess.STDOUT).returncode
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
