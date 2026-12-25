# winstaller

Builds a Windows Installer package (`.msi`) from a folder and a short JSON5 file. No XML, no GUIDs, no install sequences.

> **Status: early.** It makes MSIs with files, shortcuts, file types, PATH and registry values, and checks them. COM,
> Explorer handlers and services are still to come: see the milestones in [docs/plan.md](docs/plan.md).

## The idea

Windows Installer handles upgrades, uninstall and rollback well, but its packages are hard to author by hand. Most apps
need only a small part of it. winstaller supports that part and makes the difficult decisions itself.

```json5
{
  id: "com.example.hello",          // never change this after the first release
  name: "Hello",
  version: "1.2.0",
  publisher: "Example",
  source: "build/staging",          // everything in here ships
  scope: "user",                    // or "machine"
  shortcuts: [{ name: "Hello", target: "bin/hello.exe", in: "startMenu" }],
  fileTypes: [{ ext: ".hello", name: "Hello Document", open: "bin/hello.exe" }],
}
```

```
winstaller build hello.json5
```

`winstaller init` writes a starter file. [schema/winstaller.schema.json](schema/winstaller.schema.json) describes every key,
for editors and other programs; a config can name it with `"$schema"`.

Fill the source folder however you like. With CMake: `cmake --install build --prefix build/staging`.

## Planned for version 1

| In | Out |
|---|---|
| Files, shortcuts, icon | Custom actions (code run during the install) |
| File types, registry values, PATH | Drivers |
| Upgrades, downgrade protection, clean uninstall | Selectable features, patches, merge modules |
| COM classes and Explorer handlers (thumbnails, previews) | Custom dialogs |
| Services, using built-in accounts | Editing MSI tables directly |
| Code signing with any signing tool | |

The right-hand column is deliberate. If an app needs one of those, its first run or
[Inno Setup](https://jrsoftware.org/isinfo.php) is usually the better place.

## Commands

| Command | Does |
|---|---|
| `init [app.json5]` | Writes a starter config; never overwrites a file |
| `build app.json5 [--set version=1.2.1] [--out x.msi] [--sign-command "..."]` | Builds the MSI |
| `validate app.msi [--checks darice.cub]` | Runs Microsoft's standard checks (ICE). Needs the Windows SDK's "MSI Tools" |
| `inspect app.msi` | Lists what is in an MSI, also one made with another tool |
| `diff old.msi new.msi` | Finds upgrade problems between two releases. Run it before you publish one |

Exit codes are `0` for success, `1` for a problem in the input and `2` for an internal failure.

### Signing

`--sign-command` runs any signing tool, first on the unsigned `.exe` and `.dll` files (on copies) and then on the MSI.
`{file}` stands for the file and `{name}` for the app's name; both get quotes if they have none.

```
winstaller build hello.json5 --sign-command "signtool sign /fd sha256 /tr http://timestamp.example.com /td sha256 /n Example /d {name} {file}"
```

winstaller never prints the command, because it can hold a password. It checks that each file really has a signature, and
warns if one has no timestamp.

### For other programs

With `--json`, a command prints one JSON object per line to standard output and nothing else. `type` says which kind:

| `type` | Other members |
|---|---|
| `progress` | `step`, and for some steps `file`, `done` and `total` |
| `diagnostic` | `severity` (`error`, `warning`, `note`), `code`, `message`, and if known `file`, `line`, `column` (from 1) |
| `package` | From `inspect`: everything in the MSI |
| `diff` | From `diff`: the files `added`, `removed` and `changed` |
| `result` | Always last: `command`, `exitCode`, and `output` if a file was written |

`code` is stable, `message` is not. Ignore members and types you don't know.

## Building

Needs CMake 3.24 or later and a C++17 compiler. The first configure downloads GoogleTest. From a Visual Studio
developer prompt:

```
cmake --preset ninja-debug
cmake --build --preset ninja-debug
out\ninja\ninja-debug\unittests\winstaller_tests.exe
python tests\cli\test_cli.py
```

The `x64-Debug` and `x64-Release` presets use the Visual Studio 2026 generator, which needs CMake 4.2 or later.

The result is a single `winstaller.exe` with no runtime to install.

## Licence

Not chosen yet.
