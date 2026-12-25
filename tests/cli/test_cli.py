"""Runs winstaller.exe the way a person or another program does, and checks what it prints and writes.

    python tests/cli/test_cli.py [--build-dir out/ninja/ninja-debug]

Installs nothing. Everything happens in a temp folder that is deleted at the end. The signing test makes a certificate
of its own, in a file and never in Windows' certificate store, and needs signtool.exe from the Windows SDK; the validate
test needs the SDK's MSI tools. Without them those tests are skipped, and the last line says so.
"""

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import uuid
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
PASSWORD = "Secret-word-1"


class Failure(Exception):
    pass


class Skipped(Exception):
    pass


def equal(description, actual, expected):
    if actual != expected:
        raise Failure(f"{description}:\n    got      {actual!r}\n    expected {expected!r}")


def contains(description, text, part):
    if part not in text:
        raise Failure(f"{description}: no {part!r} in\n{text}")


class Tool:
    """Runs winstaller.exe in one test's own folder. Owned by that test."""

    def __init__(self, exe, build_dir, folder):
        self.exe_ = exe
        self.build_dir = build_dir
        self.folder = folder

    def run(self, *arguments):
        return subprocess.run([str(self.exe_), *map(str, arguments)], cwd=self.folder, capture_output=True, text=True,
                              encoding="utf-8", timeout=120)

    def json(self, *arguments, exit_code=0):
        """The objects it prints with --json, which must also be all it prints."""
        result = self.run(*arguments, "--json")
        objects = [json.loads(line) for line in result.stdout.splitlines()]
        equal(f"exit code of {arguments[0]}: {result.stdout[-1500:]}", result.returncode, exit_code)
        equal("standard error", result.stderr, "")
        equal("last line", (objects[-1]["type"], objects[-1]["exitCode"]), ("result", exit_code))
        return objects

    def config(self, name="app.json5", **changes):
        stage = self.folder / "stage/bin"
        stage.mkdir(parents=True, exist_ok=True)
        shutil.copy(self.build_dir / "tests/install/testapp/1.0.0/winstallertest.exe", stage / "app.exe")
        (self.folder / "stage/read me.txt").write_bytes(b"hello")
        values = {"id": "com.example.cli", "name": "Cli Test", "version": "1.0.0", "publisher": "Example", "source": "stage",
                  "shortcuts": [{"name": "Cli Test", "target": "bin/app.exe"}], "path": ["bin"], **changes}
        (self.folder / name).write_text(json.dumps(values), encoding="utf-8")
        return name


def diagnostics(objects):
    return [(each["severity"], each["code"]) for each in objects if each["type"] == "diagnostic"]


def test_init(tool):
    result = tool.run("init")
    equal("exit code", result.returncode, 0)
    written = (tool.folder / "installer.json5").read_text(encoding="utf-8")
    contains("starter config", written, "NEVER change it")
    again = tool.json("init", exit_code=1)
    equal("an existing file", diagnostics(again), [("error", "file")])
    equal("the file is unchanged", (tool.folder / "installer.json5").read_text(encoding="utf-8"), written)
    errors = [each for each in tool.json("build", "installer.json5", exit_code=1) if each["type"] == "diagnostic"]
    equal("a starter config doesn't build", [each["file"] for each in errors], ["installer.json5"] * 2)


def test_usage(tool):
    contains("help", tool.run("--help").stdout, "--sign-command")
    for arguments in (["nonsense"], ["build"], ["build", "a", "b"], ["build", "a", "--out"], ["diff", "a"], ["inspect", "--x"]):
        equal(str(arguments), diagnostics(tool.json(*arguments, exit_code=1)), [("error", "usage")])
    equal("no command", tool.run().returncode, 1)
    equal("a missing file", diagnostics(tool.json("inspect", "missing.msi", exit_code=1)), [("error", "file")])


def test_config_errors(tool):
    (tool.folder / "bad.json5").write_text('{\n  id: "com.example.cli",\n  shortcut: [],\n}', encoding="utf-8")
    errors = [each for each in tool.json("build", "bad.json5", exit_code=1) if each["type"] == "diagnostic"]
    unknown = [each for each in errors if "shortcuts" in each["message"]][0]
    equal("position", (unknown["file"], unknown["line"], unknown["column"], unknown["severity"], unknown["code"]),
          ("bad.json5", 3, 3, "error", "config"))
    contains("as text", tool.run("build", "bad.json5").stderr, "bad.json5:3:3: unknown key")


def test_round_trip(tool):
    objects = tool.json("build", tool.config(), "--out", "a.msi")
    equal("output", objects[-1]["output"], str(tool.folder / "a.msi"))
    equal("steps", [each["step"] for each in objects if each["type"] == "progress"], ["config", "files", "package"])
    equal("unsigned", diagnostics(objects), [("note", "unsigned")])

    package = tool.json("inspect", "a.msi")[0]
    app = "ProgramFiles64Folder/Cli Test"
    for code in ("productCode", "packageCode"):   # new in every build
        equal(code, bool(re.fullmatch(r"\{[0-9A-F-]{36}\}", package.pop(code))), True)
    size = (tool.folder / "stage/bin/app.exe").stat().st_size
    marker = {"root": "HKCU", "x86View": False, "key": r"Software\winstaller\com.example.cli", "value": "#1"}
    # The GUIDs here are frozen, see include/winstaller/guid.h.
    codes = {}
    namespace = uuid.UUID("4e0b6d1f-9352-4c7a-a83d-5b61f20c97e4")

    def code(name):
        return "{" + str(uuid.uuid5(namespace, name)).upper() + "}"

    for key, place in (("exe", "bin/app.exe"), ("text", "read me.txt"), ("shortcut", "shortcut:startmenu/cli test.lnk"),
                       ("path", "path:cli test/bin")):
        codes[key] = code(f"component\ncom.example.cli\nuser\n{place}")
    text = package["files"][1]
    equal("a hash", bool(re.fullmatch(r"-?\d+( -?\d+){3}", text.pop("hash"))), True)
    equal("inspect", package, {
        "type": "package", "name": "Cli Test", "version": "1.0.0", "publisher": "Example", "scope": "user",
        "architecture": "x64", "installFolder": app, "upgradeCode": code("upgrade\ncom.example.cli"),
        "madeWith": "winstaller",
        "files": [{"path": app + "/bin/app.exe", "size": size, "version": "1.0.0.0", "component": codes["exe"]},
                  {"path": app + "/read me.txt", "size": 5, "component": codes["text"]}],
        "shortcuts": [{"path": "ProgramMenuFolder/Cli Test", "target": r"{app}\bin\app.exe", "component": codes["shortcut"]}],
        "environment": [{"name": "PATH", "machine": False, "value": r"{app}\bin", "component": codes["path"]}],
        "services": [],
        "registry": [{**marker, "name": "path:Cli Test/bin", "component": codes["path"]},
                     {**marker, "name": "shortcut:startMenu/Cli Test.lnk", "component": codes["shortcut"]}],
        "signed": False, "timestamped": False,
    })
    contains("as text", tool.run("inspect", "a.msi").stdout, "bin/app.exe  ")


def test_diff(tool):
    tool.json("build", tool.config(), "--out", "old.msi")
    tool.json("build", "app.json5", "--set", "version=1.1.0", "--out", "new.msi")
    tool.json("build", tool.config("machine.json5", scope="machine", version="1.1.0"), "--out", "machine.msi")
    tool.json("build", tool.config("other.json5", id="com.example.other", version="1.1.0"), "--out", "other.msi")
    equal("a good release", tool.json("diff", "old.msi", "new.msi"), [
        {"type": "diff", "added": [], "removed": [], "changed": []}, {"type": "result", "command": "diff", "exitCode": 0}])
    for new, code in (("machine.msi", "scope-changed"), ("other.msi", "id-changed"), ("old.msi", "same-build")):
        equal(new, diagnostics(tool.json("diff", "old.msi", new, exit_code=1)), [("error", code)])
    equal("the wrong order", diagnostics(tool.json("diff", "new.msi", "old.msi", exit_code=1)), [("error", "lower-version")])


def test_validate(tool):
    tool.json("build", tool.config(), "--out", "a.msi")
    result = tool.run("validate", "a.msi", "--json")
    if '"no-checks"' in result.stdout:
        raise Skipped("the SDK's MSI tools are not installed")
    equal("only what is expected", diagnostics(tool.json("validate", "a.msi")), [("note", "ICE40"), ("note", "ICE61")])


def find_signtool():
    kits = Path(os.environ.get("ProgramFiles(x86)", "C:/")) / "Windows Kits/10/bin"
    found = sorted(kits.glob("10.*/x64/signtool.exe"), key=lambda path: [int(n) for n in path.parts[-3].split(".")])
    if not found:
        raise Skipped("signtool.exe is not installed")
    return found[-1]


def test_signing(tool):
    signtool = find_signtool()
    # Timestamps need a server, so this only checks that a missing one is noticed, and that one is seen in Microsoft's file.
    create = ("$k=[Security.Cryptography.RSA]::Create(2048);"
              "$r=New-Object Security.Cryptography.X509Certificates.CertificateRequest('CN=winstaller test',$k,"
              "[Security.Cryptography.HashAlgorithmName]::SHA256,[Security.Cryptography.RSASignaturePadding]::Pkcs1);"
              "$o=New-Object Security.Cryptography.OidCollection;"
              "[void]$o.Add((New-Object Security.Cryptography.Oid '1.3.6.1.5.5.7.3.3'));"
              "$r.CertificateExtensions.Add((New-Object Security.Cryptography.X509Certificates.X509EnhancedKeyUsageExtension($o,$true)));"
              "$c=$r.CreateSelfSigned([DateTimeOffset]::Now.AddDays(-1),[DateTimeOffset]::Now.AddDays(1));"
              "[IO.File]::WriteAllBytes($env:PFX,$c.Export('Pfx',$env:PFX_PASSWORD))")
    pfx = tool.folder / "test certificate.pfx"
    made = subprocess.run(["powershell", "-NoProfile", "-NonInteractive", "-Command", create], capture_output=True, text=True,
                          env={**os.environ, "PFX": str(pfx), "PFX_PASSWORD": PASSWORD}, timeout=60)
    equal("making a certificate: " + made.stderr, pfx.exists(), True)

    command = f'"{signtool}" sign /q /fd sha256 /f "{pfx}" /p {PASSWORD} /d "{{name}}" {{file}}'
    config = tool.config()
    original = (tool.folder / "stage/bin/app.exe").read_bytes()
    objects = tool.json("build", config, "--out", "signed one.msi", "--sign-command", command)
    equal("a missing timestamp", diagnostics(objects), [("warning", "no-timestamp")])
    equal("the program and the MSI are signed", [each["step"] for each in objects if each["type"] == "progress"],
          ["config", "files", "sign", "package", "sign"])
    equal("the original is unchanged", (tool.folder / "stage/bin/app.exe").read_bytes() == original, True)
    package = tool.json("inspect", "signed one.msi")[0]
    equal("the MSI", (package["signed"], package["timestamped"]), (True, False))
    equal("the signed program is packed", package["files"][0]["size"] > len(original), True)
    equal("nothing else is left", sorted(path.name for path in tool.folder.glob("*.msi")), ["signed one.msi"])

    failed = tool.run("build", config, "--out", "signed one.msi", "--sign-command", command.replace(PASSWORD, "Wrong-word"), "--json")
    equal("a wrong password", failed.returncode, 1)
    contains("the reason", failed.stdout, '"code":"signing"')
    equal("the password isn't shown", "Wrong-word" in failed.stdout + failed.stderr, False)
    equal("the old MSI is still there", tool.json("inspect", "signed one.msi")[0]["packageCode"], package["packageCode"])

    # A file that is signed already keeps its signature.
    shutil.copy(signtool, tool.folder / "stage/bin/signed.exe")
    objects = tool.json("build", config, "--out", "two.msi", "--sign-command", command)
    equal("files to sign", [each["total"] for each in objects if "total" in each], [1])


def main():
    parser = argparse.ArgumentParser(description="Tests of the command line. Installs nothing.")
    parser.add_argument("--build-dir", type=Path, default=ROOT / "out/ninja/ninja-debug")
    build_dir = parser.parse_args().build_dir.resolve()
    tests = {name: value for name, value in globals().items() if name.startswith("test_")}
    failed = skipped = 0
    with tempfile.TemporaryDirectory(prefix="winstaller cli \u017c ") as work:
        def run(item):
            name, test = item
            folder = Path(work) / name
            folder.mkdir()
            try:
                test(Tool(build_dir / "winstaller.exe", build_dir, folder.resolve()))
                return name, "ok", ""
            except Skipped as reason:
                return name, "skipped", str(reason)
            except Exception as error:   # one broken test must not hide the others
                return name, "FAILED", f"{type(error).__name__}: {error}"

        with ThreadPoolExecutor(4) as pool:
            for name, state, details in pool.map(run, tests.items()):
                failed += state == "FAILED"
                skipped += state == "skipped"
                print(f"  {state:8}{name}" + (f"  {details}" if details else ""))
    print(f"{failed} failed" if failed else "All passed", f"({skipped} skipped)" if skipped else "")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
