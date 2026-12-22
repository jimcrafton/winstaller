# CLAUDE.md

## Project
`winstaller`: command-line tool that builds an MSI from a folder and a short JSON5 config (Windows/MSVC, C++17).
Author: Jim Crafton. Main consumer: the `codetools` IDE in `jimcrafton/cpp_codetools`, which runs `winstaller.exe`.
- `winstaller_core` (static lib, `include/winstaller/`, `src/`): identity, version, later config and model. Portable:
  no Windows headers
- `winstaller` (exe, `src/main.cpp`): thin command line
- `winstaller_tests` (`unittests/`): GoogleTest
- `docs/plan.md`: design, scope and milestones. Read it before adding a feature. `docs/ms-0.md`: the current task

## Rules
- Always use braces for `for`/`while`/`do` loops; no single-line loops.
- Always use braces for `if`/`else` blocks; no single-line if statements.
- Do not commit or push; the user makes all commits.
- Never run the built MSI, `msiexec` or the install tests without asking first: they change the user's machine. When
  allowed, install only the test product (`com.example.winstallertest`), and always finish with its uninstall.
- Never delete registry keys or files to "clean up" after a failed install. Report what was left behind: it is a bug.

## Scope (settled with the user; ask before changing any of it)
- No WiX: not as a dependency, not its libraries, not its XML format.
- No custom actions, no drivers, no config key that writes raw MSI tables.
- Never run `DllRegisterServer`: COM registration is registry rows the tool writes.
- An unsigned MSI builds successfully. The tool never handles signing keys or passwords.

## Identity is frozen
- `src/guid.cpp` derives upgrade and component codes. Changing the namespace, the name format or the path rules breaks
  upgrades for every installed product. If `Guid.DerivedCodesNeverChange` fails, fix the code, never the expected values.
- Product codes and package codes are the opposite: random, new for every build.

## Windows Installer
- Check behavior against Microsoft's Windows Installer docs or a real test; don't rely on memory. Points marked
  **(verify)** in `docs/plan.md` are unproven: when one is settled, replace the mark with the answer and how it was checked.
- Use the wide (`W`) functions; strings in the core are UTF-8 and are converted at the API boundary.
- Every MSI call's result is checked. Errors carry the function name, the code and `MsiGetLastErrorRecord`'s text.

## Conventions (same as cpp_codetools)
- Private members end in `_` (`name_`), not `m_name`.
- Indices, sizes and counts are `std::size_t`, never `int`, except where a Windows API takes something else.
- "Shouldn't happen" checks `throw std::runtime_error("Class::method: ...")`, not `assert()`.
- Mistakes in the user's config are not exceptions: return a message that says what is wrong and how to fix it.
- No `std::min`/`std::max` (Windows.h macro clashes): use a comparison.
- A pointer-shaped C API resource gets a `unique_ptr` + custom-deleter alias; one that isn't pointer-shaped
  (`MSIHANDLE`) gets a small hand-written RAII class.
- Before writing a new class, state its purpose and owner in one line.
- No new dependencies without asking. For JSON5 (MS-1), copy the `lex` lexer and parser from cpp_codetools
  (`lexer_base`, `json5_lexer`, `json5_ast`, `json5_parser`); don't write a second one.

## Build
- **Use the PowerShell tool, not Bash** (MSYS rewrites `/c` and breaks `cmd /c`):
```powershell
  cmd /c '"C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" && cd /d D:\code\winstaller && cmake --preset ninja-debug && cmake --build --preset ninja-debug'
```
- Presets build into `out/ninja/<preset>/` (Ninja) or `build/` (Visual Studio).
- Redirect build output to a log and grep for `error `/`warning `/`FAILED`; inline output gets truncated.
- Builds stay free of warnings at `/W4`.
- The runtime is static (`/MT`) so the exe runs on a clean machine. Don't change it.
- New source files go in `CMakeLists.txt` by name; no globbing.

## Tests
- Run the test exe directly (`out\ninja\ninja-debug\unittests\winstaller_tests.exe`, `--gtest_filter=` to narrow);
  never `ctest`.
- Install tests are Python, standard library only (`tests/install/`, from MS-0).
