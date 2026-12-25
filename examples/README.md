# Examples

Five small but complete apps. Each folder has the source code, the files that ship with the app, and an `installer.json5`
with comments. Copy the one that is closest to yours.

| Example | Kind of app | Installs to | Administrator |
|---|---|---|---|
| [quick-notes](quick-notes/installer.json5) | A window, templates, help and a file type | `%LocalAppData%\Programs\Quick Notes` | No |
| [color-tools](color-tools/installer.json5) | Two console programs, a shared DLL and data, on PATH | `%LocalAppData%\Programs\Color Tools` | No |
| [journal](journal/installer.json5) | An app with files that its user changes | The program in `%LocalAppData%\Programs\Journal`, the user's files in `%AppData%\Example\Journal` | No |
| [shape-studio](shape-studio/installer.json5) | A window, a console program, a shared DLL, plugins, two file types | `C:\Program Files\Shape Studio` | Yes |
| [heartbeat](heartbeat/installer.json5) | A Windows service and a console program | `C:\Program Files\Heartbeat`, with its log in `%ProgramData%\Example\Heartbeat` | Yes |

## Where files go

- **`scope` decides the place.** `"user"` installs for one person without an administrator, `"machine"` for everyone.
- **The folders come from your build.** Everything below `source` ships, with the same folders inside it. In these examples
  `cmake --install` fills it: see the `install(...)` lines in each `CMakeLists.txt`.
- **App data is the app's job.** An MSI replaces and removes what it installed, so a settings file that it put in `%AppData%`
  would lose the user's changes. `journal` shows what to do instead: the MSI installs the originals beside the program, and
  the app copies the missing ones to the user's folder when it starts (`src/user_data.cpp`). An upgrade can bring new files
  that way, changed files stay, and it works for every user of the PC.
- An app can't write to its own folder in Program Files. `heartbeat` writes to `%ProgramData%`.

## Building them

Build winstaller first. Then, in a Visual Studio developer prompt:

```
python examples\build_examples.py
```

That makes `out\ninja\ninja-debug\examples\<example>.msi` and runs `winstaller validate` on each. By hand, for one:

```
cd examples\quick-notes
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
cmake --install build --prefix build/staging
winstaller build installer.json5
```

These ids start with `com.example`. Use your own, and never change it after the first release.
