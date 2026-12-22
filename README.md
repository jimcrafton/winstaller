# winstaller

Builds a Windows Installer package (`.msi`) from a folder and a short JSON5 file. No XML, no GUIDs, no install sequences.

> **Status: early.** `winstaller build` makes an MSI with files, shortcuts, file types, PATH and registry values. Milestone
> MS-1 in [docs/plan.md](docs/plan.md) is still being tested, so don't ship a product with it yet.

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

Only `build` works yet.

| Command | Does |
|---|---|
| `init` | Writes a starter config |
| `build` | Builds the MSI |
| `validate` | Runs the Windows SDK's standard checks |
| `inspect` | Lists what is in an MSI |
| `diff` | Finds upgrade problems between two releases |

Other programs can drive it: `--json` will report progress and errors one JSON object per line. Exit codes are `0` for
success, `1` for a problem in the input and `2` for an internal failure.

## Building

Needs CMake 3.24 or later and a C++17 compiler. The first configure downloads GoogleTest. From a Visual Studio
developer prompt:

```
cmake --preset ninja-debug
cmake --build --preset ninja-debug
out\ninja\ninja-debug\unittests\winstaller_tests.exe
```

The `x64-Debug` and `x64-Release` presets use the Visual Studio 2026 generator, which needs CMake 4.2 or later.

The result is a single `winstaller.exe` with no runtime to install.

## Licence

Not chosen yet.
