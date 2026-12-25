"""Prepares the machine-scope install tests for Windows Sandbox, a throw-away Windows.

    python tests/install/sandbox.py [--build-dir out/ninja/ninja-debug] [--start]

Writes out/sandbox/winstaller.wsb; opening it, or --start, runs every test in the sandbox. This machine isn't changed.
The results appear in out/sandbox/results/<time>/, and summary.txt last. Needs the Windows feature "Windows Sandbox".
"""

import argparse
import os
import sys
import time
from pathlib import Path
from xml.sax.saxutils import escape

ROOT = Path(__file__).resolve().parents[2]


def mapped(host, guest, read_only):
    return (f"    <MappedFolder><HostFolder>{escape(str(host))}</HostFolder><SandboxFolder>{guest}</SandboxFolder>"
            f"<ReadOnly>{'true' if read_only else 'false'}</ReadOnly></MappedFolder>\n")


def main():
    parser = argparse.ArgumentParser(description="Prepares the machine-scope install tests for Windows Sandbox.")
    parser.add_argument("--build-dir", type=Path, default=ROOT / "out/ninja/ninja-debug")
    parser.add_argument("--start", action="store_true", help="open the sandbox now")
    options = parser.parse_args()
    build_dir = options.build_dir.resolve()
    if not (build_dir / "winstaller.exe").exists():
        sys.exit(f"{build_dir} has no winstaller.exe. Build first.")

    if not (build_dir / "examples").exists():
        sys.exit(f"{build_dir} has no examples. Run examples/build_examples.py first.")

    results = ROOT / "out/sandbox/results" / time.strftime("%Y-%m-%d-%H%M%S")
    results.mkdir(parents=True)
    # Only what the tests need, and only the results folder can be written to. No network.
    command = (r"C:\test\python\python.exe -B -X utf8 C:\test\install\run_machine_tests.py --in-vm "
               r"--build-dir C:\test\build --results C:\test\results")
    file = ROOT / "out/sandbox/winstaller.wsb"
    file.write_text(
        "<Configuration>\n  <Networking>Disable</Networking>\n  <ClipboardRedirection>Disable</ClipboardRedirection>\n"
        "  <MappedFolders>\n"
        + mapped(sys.base_prefix, r"C:\test\python", True) + mapped(ROOT / "tests/install", r"C:\test\install", True)
        + mapped(build_dir, r"C:\test\build", True) + mapped(results, r"C:\test\results", False)
        + f"  </MappedFolders>\n  <LogonCommand><Command>{escape(command)}</Command></LogonCommand>\n</Configuration>\n",
        encoding="utf-8")
    print(f"Sandbox file: {file}\nResults:      {results}")
    if options.start:
        if not (Path(os.environ["SystemRoot"]) / "System32/WindowsSandbox.exe").exists():
            sys.exit('Windows Sandbox is not turned on. Turn on "Windows Sandbox" in Windows Features first.')
        os.startfile(file)
    return 0


if __name__ == "__main__":
    sys.exit(main())
