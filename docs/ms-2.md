# MS-2: check a package before it ships

`init`, `--json`, `validate`, `inspect`, `diff`, `--sign-command` and the JSON Schema. Background: [plan.md](plan.md); how to
use them: [README.md](../README.md).

## Decided (2026-12-25)

- **`validate`** finds `darice.cub` where Orca or MsiVal2 is installed. Otherwise it unpacks it from the SDK's own
  `MsiVal2-x86_en-us.msi` into a temp folder, without installing it. It works on a copy of the MSI.
  - An error makes the exit code 1; a warning doesn't. The warnings that `plan.md` accepts are shown once each, as notes.
  - An Arm64 package can't be opened on an x64 PC, so the copy that is checked claims to be x64.
- **`inspect`** reads any MSI. `diff` only takes winstaller's, because its rules depend on how winstaller upgrades.
- **`--sign-command`** signs every shipped `.exe` and `.dll` without a signature of its own, also those of other projects: the
  tool can't tell whose they are. With a service that counts signatures, that matters for an app with many unsigned DLLs.
  - The command runs directly, not through a shell. To run a batch file, start it with `cmd /c`.
  - "Unsigned" means no signature inside the file. One that is only in a Windows catalog counts as unsigned.
- Every config error has the code `config`; the position says the rest.

## Tests

- Unit tests, with Microsoft's checks on packages for both scopes and for Arm64.
- `tests/cli/test_cli.py` runs the exe: every command, `--json`, and signing with a certificate made for the test.
- codetools (3,235 files): `validate` gives 0 errors, 0 warnings and 3 expected notes in 30 seconds; `diff` takes 1 second.
- Machine-wide install tests: all eight pass in Windows Sandbox (2026-12-25), with the new `test_upgrades.py scope`.

## Settled by the user (2026-12-25)

- The elevation prompt shows the app's name for a signed MSI. It comes from the signature's description, so keep
  `/d {name}` in the sign command. Not tested here.
