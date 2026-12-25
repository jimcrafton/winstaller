# MS-1: a real app from a config file

Replace the hard-coded MS-0 product with `winstaller build app.json5`: folder trees, both scopes, file types, PATH,
registry values, icon and downgrade block. Done when cpp_codetools installs from a config. Background and scope:
[plan.md](plan.md). What is already proven: [ms-0.md](ms-0.md).

## Decided (2026-12-21)

Details are in `plan.md`.

- The architecture comes from the programs the config names. Other shipped files can be anything.
- A new build of the same version replaces the installed one. ICE61 warns about it; `plan.md` lists it.
- One component per file type, PATH folder and registry value, with frozen GUID rules.
- The project's install rules ship the VC++ runtime.

## Build, in this order

1. **Failed upgrade test**, before anything else: the upgrade design depends on it. Install 1.0.0, then a 1.1.0 whose
   cabinet the test has damaged. 1.0.0 must still be there and work. **Done 2026-12-21:** it failed, and passes since the
   old version is removed after `InstallFinalize` (see `plan.md`, Upgrades).
2. **JSON5 parser**: copy `lexer_base`, `json5_lexer`, `json5_ast`, `json5_parser` and their tests from cpp_codetools into
   `lex`. Don't edit the copies; note the source commit. The parser takes `std::wstring_view` and counts lines and
   columns from 0. Convert UTF-8 at the edge without Windows headers, and report positions from 1. **Done.**
3. **`Config`** (`config.h`, portable): parsed file to plain structs, or a list of errors. It reports every error it can
   find, each as `file:line:column: message`, with a suggestion for an unknown key. **Done.**
   - Also done: changed name, changed architecture, another build of the same version, and the downgrade block, each with an
     install test (`plan.md`, Upgrades).
4. **`PackageModel`** (`package_model.h`, portable): config plus the list of files to directories, components, files and
   registry rows. No Windows Installer calls, so its tests compare rows. File versions and hashes stay in the writer. **Done.**
5. **`PackageWriter`** writes a `PackageModel`. `--ms0`, `buildMs0` and the `Package` struct go away. **Done.**
6. **`build <config> [--set version=<v>] [--out <msi>]`.** Relative paths in the config start at the config's folder.
   Default output: `<name>-<version>.msi` in the current folder. **Done.**
7. **Install tests** for the new pieces, then codetools. **`user` scope done 2026-12-22, run again 2026-12-25:** all of `tests/install/` passes on
   Windows 11 (shared code in `harness.py`). The icon in Installed Apps
   was added and passes too.
   - **`machine` scope done 2026-12-24:** every test passes in Windows Sandbox. `sandbox.py --start` runs them all there;
     `run_machine_tests.py` does in any other VM.
   - Found by these tests: an upgrade from x86 to x64 left the old folder, PATH entry and registry values behind. Fixed with
     the `x86:` GUID paths (`plan.md`, Identity).
   - `test_second_user.py`: another administrator can use, repair and uninstall the app. The first user keeps the shortcut's
     key path, a known limit (`plan.md`, Scope).
   - **codetools done 2026-12-24** (`codetools_sandbox.py`, Windows Sandbox, without elevation): 3,235 files install in 15
     seconds and upgrade in 31. The IDE starts, opens a folder and closes, the bundled Python and Claude engine run, and the
     uninstall leaves nothing but the IDE's own settings. Tested with a build of 0.1.3641; the upgrade was the same build
     with another version number and one file swapped. Not tested: a Claude conversation, which needs a login.

Config keys: `id`, `name`, `version`, `publisher`, `source`, `exclude`, `scope`, `icon`, `shortcuts`, `fileTypes`, `path`,
`registry`. `shell`, `com` and `services` give "not supported yet", not "unknown key".

## Get right

**Files**
- Codetools ships about 7,000 files, mostly Python. Short names must be unique within each folder: number them (`~2`,
  `~3`...) in a stable order. `msiFileName` always uses `~1` today.
- `File` and `Media` allow 32,767 files with the standard columns. More is an error with a clear message.
- Keys must be valid identifiers of at most 72 characters: use counters (`f1`, `d1`), not names.
- Two paths that differ only in case are an error. So is a config path (`target`, `open`, `path`) that isn't shipped.
- Nested folders must go away on uninstall. MS-0 proved this for one folder only.
- Names outside ASCII: the docs describe ANSI code pages for the database and don't say UTF-8 (65001) works **(verify)**.
  If it doesn't, reject such names with a clear message.

**Scope**
- `machine`: `ALLUSERS=1`, no `MSIINSTALLPERUSER`, and no "no elevation" bit in Word Count.
- Shortcuts in `machine` scope: ICE43 wants an HKCU key path, but the install is for everyone. An HKCU key path
  passes ICE43, and repairs correctly for a second user. **Checked 2026-12-24** (`test_second_user.py`).

**File types, registry, PATH**
- Use `Registry.Root` -1, which follows the scope: HKCU or HKLM. File types go under `Software\Classes`: a ProgId with its
  open command, listed in the extension's `OpenWithProgids`. Don't take over an extension another app already owns.
- `{app}` becomes `[INSTALLDIR]`, which ends in a backslash; decide whether `{app}` keeps it and test it. All other text is
  literal: escape `[` and `]` as `[\[]` and `[\]]`, and a leading `#` in a value as `##`.
- PATH uses the `Environment` table: name `=-PATH` (`=-*PATH` for `machine`), value `[~];<folder>`. **A mistake here damages
  the user's PATH.** The test compares its exact text and registry type before and after.

**Downgrade block**
- A second `Upgrade` row that only detects newer versions, and a `LaunchCondition` on its property. `LaunchConditions` runs
  after `FindRelatedProducts`. Microsoft's own recipe uses a type 19 custom action, which the plan rules out, so check that
  the condition works in the UI and with `/qn`, and never blocks repair or uninstall. **Checked 2026-12-22** in `user`
  scope (`test_install.py`): refused with the message both ways, by `LaunchConditions` in each sequence; repair and
  uninstall work.

## cpp_codetools

Work in the other repo, agreed separately. Today it isn't ready to be packaged:

- It has no `install()` rules of its own, so there is nothing to fill `source` with. The build folder also holds tests,
  symbols and `.newui.bak` files.
- Only a debug build exists in `out/`. An installer needs a release build.
- `VERSION.state` says `0.1.0.3539`, and a fourth number is rejected. Pass `--set version=0.1.3539` instead.
- `codetools.exe` accepts a folder on its command line, not a file. Until that changes, a `.ctdiagram` file type can't
  open its file, so leave it out of the config and test file types with the test app.

## Done when

| Step | Check |
|---|---|
| Test app, `user` scope | Install, upgrade, repair, uninstall: nested folders, file type, PATH, registry value; nothing left behind |
| Test app, `machine` scope | The same, elevated, in a VM |
| Failed upgrade | The old version still works, with one entry in Installed Apps |
| Install 1.0.0 over 1.1.0 | Blocked with a clear message; 1.1.0 untouched |
| Two builds of the same version | One entry in Installed Apps |
| Config mistakes | Unknown key, missing file, bad version, broken JSON5: exit code 1, with file, line and column |
| cpp_codetools, `user` scope | Installs, starts, opens a folder, upgrades, uninstalls; nothing left behind |

Also: no `/W4` warnings, unit tests pass, and the ICE checks report no errors for both scopes, or each one is listed with a
reason. Move every answer to a **(verify)** into `plan.md`.

Ask before each run of an install test (see CLAUDE.md). `machine` scope and codetools each need their own yes:
CLAUDE.md allows installing only the test product.

## Not in MS-1

`init`, `--json`, `validate`, `inspect`, `diff`, signing and the JSON Schema (MS-2; the plan gives `init` no milestone yet).
COM, shell handlers and services (MS-3).
