# winstaller

Builds a Windows Installer package (`.msi`) from a folder and a short JSON5 file. No XML, no GUIDs, no install sequences.

> **Status: early.** It makes MSIs with files, shortcuts, file types, PATH and registry values, and checks them. COM
> classes, Explorer handlers and services are new: see [docs/ms-3.md](docs/ms-3.md) for what is tested.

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

**[examples/](examples/README.md) has five complete apps:** for one user, for everyone in Program Files, on PATH, with files in
the user's app data folder, and with a service.

**Document types:** `fileTypes` gives your extension a name, your exe's icon and an open command. When someone opens such a
file, Windows starts `your.exe "C:\full\path\My file.hello"`, so read the path from the first argument. Each file starts the
program once. If the user already chose another app for the extension, Windows keeps that choice and lists yours under "Open
with".

`winstaller init` writes a starter file. [schema/winstaller.schema.json](schema/winstaller.schema.json) describes every key,
for editors and other programs; a config can name it with `"$schema"`.

Fill the source folder however you like. With CMake: `cmake --install build --prefix build/staging`.

### Explorer handlers and COM classes

```json5
shell: [
  { kind: "thumbnail", ext: ".hello", dll: "bin/helloshell.dll", clsid: "{3F2504E0-4F89-41D3-9A0C-0305E82C3301}" },
],
com: [{ clsid: "{3F2504E0-4F89-41D3-9A0C-0305E82C3302}", dll: "bin/helloclasses.dll", threading: "Both" }],
```

- `kind` is `thumbnail`, `preview`, `contextMenu` or `property`. `property` needs `scope: "machine"`.
- `clsid` is the class's GUID from your source code. A class used in `shell` doesn't have to be in `com`.
- The DLL needs no registration code. winstaller writes the registry values and never runs `DllRegisterServer`.
- **Keep handlers in a small DLL of their own, with the version in its file name** (`helloshell-1.2.0.dll`). Windows keeps a
  thumbnail handler loaded for a few seconds after it was used. With `scope: "user"`, an upgrade that has to replace a loaded
  DLL fails and leaves the old version installed. With `scope: "machine"` it works, but asks for a restart.
- Windows Installer tells Explorer about new handlers itself.
- On Windows 11, a `contextMenu` handler appears under "Show more options".

### Services

```json5
scope: "machine",
services: [{ name: "HelloSync", display: "Hello Sync", exe: "bin/hellosync.exe", account: "LocalService", start: "auto" }],
```

- `account` is `LocalService` (the default), `NetworkService` or `LocalSystem`. Use `LocalSystem` only if you must: it can do
  anything on the machine.
- `start` is `auto` (the default: with Windows, and at the end of the install) or `manual`.
- **Change a service's `name` and its exe's path together, or neither.** Windows Installer removes a service together with
  its exe's component. `winstaller diff` reports a release that gets this wrong.

A silent install (`msiexec /qn`) may close programs that use files it replaces. That is Windows' Restart Manager.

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
