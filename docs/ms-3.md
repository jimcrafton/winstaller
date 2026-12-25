# MS-3: COM classes, Explorer handlers and services

New config keys: `com`, `shell` and `services`. Done when a thumbnail handler and a service survive an upgrade. Rules and
reasons: [plan.md](plan.md); how to use them: [README.md](../README.md).

## Decided (2026-12-25)

- `threading` defaults to `Apartment`, which Microsoft asks for in Explorer handlers. For another model in a handler's class,
  list the class in `com` too. (For `property`, one Microsoft page recommends `Both` and another wants `Apartment`.)
- One class has one DLL, in `com` and `shell` together. One extension has one handler of each kind, except `contextMenu`.
- `account` defaults to `LocalService`, the account with the fewest rights.
- winstaller doesn't add the version to a handler DLL's file name. The README advises it.
- Packages without services don't have the service tables or actions.
- The new GUID paths are in `plan.md`, Identity. They can still change until a package that uses them has shipped.
- For an x86 app in `user` scope, `registry` entries in the `Software\Classes` keys that x86 programs have for themselves now get
  `x86:` in their GUID path too, so nothing stays behind when the app moves to x64. The user agreed. Unit-tested on real
  packages, not install-tested.

## Tests

- **Done:** unit tests, and Microsoft's checks on packages with every handler kind, a class and a service (0 errors, 0
  warnings).
- **Windows Sandbox, 2026-12-25** (`sandbox.py --start` runs these and all older machine-wide tests):
  - `test_services.py`: all five cases pass: upgrade with another account and repair, failed upgrade, a new product name, and the
    two mistakes that `diff` reports.
  - `test_shell.py`: every kind works after an install in both scopes, with the file type owned by another program. In `machine`
    scope an upgrade works too. In `user` scope it failed while Windows still had the DLL loaded; see `plan.md`, Locked DLLs.
    With the version in the DLL's name the upgrade works the first time, in both scopes.
  - `test_examples.py`: all five apps in `examples/` install, work and uninstall; what the app wrote for its user stays.
  - Last run: 22 of 22 passed.
- **Opening documents:** `check_installed` in `harness.py` opens documents by their file type after each install and upgrade, and
  checks that the program gets the full path as one argument. `test_examples.py` does it with a note and a drawing. Passes
  in the Sandbox: Windows starts the program without asking which app to use. Also tried on a PC with a class key from a private registry file: `"%1"` arrives whole with spaces, other
  alphabets, `%`, `&`, and at 323 characters.

## Examples

`examples/` has five complete apps. `examples/build_examples.py` builds them, makes their MSI files and validates them.
