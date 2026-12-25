"""Builds the example apps and their MSI files, and checks each MSI. Installs nothing.

    python examples/build_examples.py [example ...] [--build-dir out/ninja/ninja-debug]

Run it from a Visual Studio developer prompt, after building winstaller. The MSI files go to <build-dir>/examples/.
"""

import argparse
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent


def build(example, build_dir):
    folder = HERE / example
    msi = build_dir / "examples" / f"{example}.msi"
    winstaller = build_dir / "winstaller.exe"
    steps = [
        ["cmake", "-S", ".", "-B", "build", "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release"],
        # A clean staging folder: everything in it ships.
        ["cmake", "-E", "rm", "-rf", "build/staging"],
        ["cmake", "--build", "build"],
        ["cmake", "--install", "build", "--prefix", "build/staging"],
        [winstaller, "build", "installer.json5", "--out", msi],
        [winstaller, "validate", msi],
    ]
    output = ""
    for step in steps:
        result = subprocess.run([str(part) for part in step], cwd=folder, capture_output=True, text=True, encoding="utf-8", errors="replace")
        output = result.stdout + result.stderr
        if result.returncode != 0 or ": warning " in output:
            return f"FAILED  {example}: {' '.join(str(part) for part in step)}\n{output}"
    checks = [line for line in output.splitlines() if "checks ran" in line]
    return f"ok      {example}: {msi.name}, {checks[0] if checks else 'not checked'}"


def main():
    parser = argparse.ArgumentParser(description="Builds the examples.")
    parser.add_argument("examples", nargs="*")
    parser.add_argument("--build-dir", type=Path, default=HERE.parent / "out/ninja/ninja-debug")
    options = parser.parse_args()
    build_dir = options.build_dir.resolve()
    (build_dir / "examples").mkdir(exist_ok=True)
    examples = options.examples or sorted(path.parent.name for path in HERE.glob("*/installer.json5"))
    with ThreadPoolExecutor(3) as pool:
        results = list(pool.map(lambda example: build(example, build_dir), examples))
    print("\n".join(results))
    return 1 if any(result.startswith("FAILED") for result in results) else 0


if __name__ == "__main__":
    sys.exit(main())
