"""Install test: installs each example app, uses it and uninstalls it. Only in a virtual machine: see harness.py.

    python tests/install/test_examples.py --in-vm [--scope machine]

Build the examples first (examples/build_examples.py). --scope user tests the ones that need no administrator.
"""

import ctypes
import json
import os
import subprocess
import sys
import time
from pathlib import Path

import harness
from harness import MACHINE, PROGRAMS, check, open_document, service, snapshot, stored_path

APP_DATA = Path(os.environ["APPDATA"])
PROGRAM_DATA = Path(os.environ["ProgramData"])


def output_of(*command):
    result = subprocess.run([str(part) for part in command], capture_output=True, text=True, timeout=60)
    return (result.stdout + result.stderr).strip()


def opens_a_window(document, window_class):
    """Opens a document as a double-click does, returns the title of the app's window, and ends that app."""
    open_document(document)
    title = ctypes.create_unicode_buffer(200)
    for _ in range(100):
        window = ctypes.windll.user32.FindWindowW(window_class, None)
        if window:
            ctypes.windll.user32.GetWindowTextW(window, title, 200)
            process = ctypes.c_ulong()
            ctypes.windll.user32.GetWindowThreadProcessId(window, ctypes.byref(process))
            subprocess.run(["taskkill", "/f", "/pid", str(process.value)], capture_output=True)
            time.sleep(1)   # until its exe can be removed
            break
        time.sleep(0.1)
    return title.value


def new_document(session, name, contents):
    path = session.folder_ / name
    path.write_text(contents, encoding="utf-8")
    return path


def on_path(folder):
    return str(folder).lower() in (stored_path() or ("", 0))[0].lower().split(";")


def quick_notes(session, folder):
    title = opens_a_window(new_document(session, "My first note.qnote", "Hello"), "QuickNotes")
    check("opening a note starts it with that note", title == "My first note.qnote - Quick Notes", title)


def color_tools(session, folder):
    mixed = output_of(folder / "bin/color-mix.exe", "#FF0000", "#0000FF", "50")
    check("color-mix works", mixed == "#800080", mixed)
    palettes = output_of(folder / "bin/color-palette.exe").split()
    check("color-palette finds the palettes", sorted(palettes) == ["autumn", "forest", "ocean"], str(palettes))
    check("the programs are on PATH", on_path(folder / "bin"))


def journal(session, folder):
    data = APP_DATA / "Example/Journal"
    check("the user has no data yet", not data.exists())
    subprocess.run([str(folder / "Journal.exe")], timeout=60)
    settings = data / "settings.ini"
    check("the app made the user's files", settings.exists() and len(list((data / "templates").iterdir())) == 3)
    check("it made today's entry", len(list((data / "entries").iterdir())) == 1)
    settings.write_text("[Journal]\nTemplate=Trip\nEditor=notepad.exe\n")
    (data / "templates/Day.txt").unlink()
    subprocess.run([str(folder / "Journal.exe")], timeout=60)
    check("a changed file stays, and a missing one comes back", "Template=Trip" in settings.read_text() and
          (data / "templates/Day.txt").exists())
    subprocess.run(["taskkill", "/f", "/im", "notepad.exe"], capture_output=True)


def shape_studio(session, folder):
    title = opens_a_window(new_document(session, "My star.shape", "star\n"), "ShapeStudio")
    check("opening a drawing starts it with that drawing", title == "My star.shape - Shape Studio", title)
    shapes = output_of(folder / "bin/shapes.exe").split()
    check("it finds its plugins", shapes == ["circle", "spiral", "star"], str(shapes))
    check("its command is on PATH", on_path(folder / "bin"))


def heartbeat(session, folder):
    said = output_of(folder / "bin/heartbeat.exe")
    check("the service runs and writes its log", "The service is running." in said and "started" in said, said)
    state = service("ExampleHeartbeat")
    check("it runs as LocalService", state is not None and state["StartName"].lower().endswith("localservice"), str(state))


# The name of the install folder, the check, and what stays after the uninstall because the app wrote it.
USER_EXAMPLES = {"quick-notes": ("Quick Notes", quick_notes, None), "color-tools": ("Color Tools", color_tools, None),
                 "journal": ("Journal", journal, APP_DATA / "Example/Journal/settings.ini")}
MACHINE_EXAMPLES = {"shape-studio": ("Shape Studio", shape_studio, None),
                    "heartbeat": ("Heartbeat", heartbeat, PROGRAM_DATA / "Example/Heartbeat/heartbeat.log")}


def main():
    options = harness.PARSER.parse_args()
    if not options.in_vm:
        sys.exit("This installs the example apps: run it in a virtual machine, with --in-vm.")
    build_dir = options.build_dir.resolve()
    work = options.work_dir.resolve() if options.work_dir else build_dir / "install-test"
    work.mkdir(parents=True, exist_ok=True)
    session = harness.Session(work)
    for example, (name, use, stays) in (MACHINE_EXAMPLES if MACHINE else USER_EXAMPLES).items():
        print(name)
        msi = build_dir / "examples" / f"{example}.msi"
        folder = PROGRAMS / name
        if folder.exists():
            sys.exit(f"{folder} is already on this machine. It was not changed.")
        package = json.loads(output_of(build_dir / "winstaller.exe", "inspect", msi, "--json").splitlines()[0])
        prefix = package["installFolder"] + "/"
        expected = {file["path"][len(prefix):] for file in package["files"]}
        before = snapshot()
        check("installs", session.msiexec(f"{example}-install", "/i", msi) == 0)
        try:
            found = {path.relative_to(folder).as_posix() for path in folder.rglob("*") if path.is_file()}
            check(f"all {len(expected)} files are in {folder}", found == expected, str(found ^ expected))
            use(session, folder)
        finally:
            check("uninstalls", session.msiexec(f"{example}-uninstall", "/x", msi) == 0)
        check("the app's folder is gone", not folder.exists())
        after = snapshot()
        check("nothing left behind, nothing else removed", after == before, str(sorted(after ^ before)[:5]))
        if stays is not None:
            check("what the app wrote is still there", stays.exists(), str(stays))
    print(f"{len(harness.failures)} failed" if harness.failures else "All passed")
    return 1 if harness.failures else 0


if __name__ == "__main__":
    sys.exit(main())
