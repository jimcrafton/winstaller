# MS-0: the smallest correct MSI

*Done. `--ms0` and `test_ms0.py` were replaced in MS-1 by config files and `tests/install/test_install.py`.*

Prove the riskiest part first: identity, upgrade and uninstall. One exe and one Start Menu shortcut, per-user, from values
hard-coded in one place. Background and scope: [plan.md](plan.md).

## Build

1. **Test app** (`tests/install/testapp/`): a tiny console exe that prints its version. Build it as 1.0.0 and 1.1.0, each
   with a matching version resource.
2. **`Database`**: RAII over `msi.dll` that creates an MSI, runs SQL, inserts rows and streams, sets the summary
   information, commits.
3. **`Cabinet`**: packs files with `cabinet.dll` (FCI). The CAB is embedded in the MSI as a stream.
4. **`PackageWriter`**: fills the tables for this one product, using `upgradeCode` and `componentCode`.
5. **`winstaller build --ms0 <exe> --set version=<v> --out <msi>`**: temporary, removed in MS-1.
6. **`tests/install/test_ms0.py`**: standard library only. Snapshots the relevant folders and registry keys, then checks
   each step below.

## Get right

- Per-user, no elevation prompt: `ALLUSERS=2` with `MSIINSTALLPERUSER=1`, and the matching summary information flag.
  Confirm where files land (expected: `%LocalAppData%\Programs`).
- A shortcut in the user's profile can't use a file as its key path under the standard checks (ICE43). Expect the shortcut
  to need its own component with an HKCU registry value as key path. Its GUID must be derived too; write the rule into
  plan.md, because it is frozen after the first release.
- Files in the CAB are named by their `File` table key and stored in sequence order.
- New product code and package code per build; same upgrade code.
- `RemoveExistingProducts` right after `InstallInitialize`.

## Done when

| Step | Check |
|---|---|
| Install 1.0.0 | Exe and shortcut exist and work; one entry in Installed Apps, with name, version and publisher |
| Upgrade to 1.1.0 | New exe in place; still exactly one entry, now 1.1.0 |
| Install 1.0.0 over 1.1.0 | Record what happens; blocking it is MS-1 |
| Repair after deleting the exe | Exe is back |
| Uninstall | No files, folders, shortcut or registry values left |

Also: no `/W4` warnings, unit tests pass, and the SDK's ICE checks report no errors, or each one is listed with a reason.

Ask before each run of the install test (see CLAUDE.md).

## Result (2026-12-21)

Done. Every step passed on Windows 11 Pro (build 26100), without elevation, and nothing was left behind.

- **Install 1.0.0 over 1.1.0:** succeeds. The exe stays 1.1.0, and Installed Apps shows both versions. Uninstalling the
  extra 1.0.0 leaves 1.1.0 working. MS-1 blocks this.
- **ICE:** no errors or warnings from the 104 checks in the SDK's `darice.cub` (10.0.26100.0). They were run by merging the
  cub into a copy of the MSI and calling `MsiDoAction` for each row of `_ICESequence`; `validate` (MS-2) can do the same.
- **Changed in MS-1:** `RemoveExistingProducts` now runs after `InstallFinalize`, because a failed upgrade didn't roll back
  properly (see `plan.md`, Upgrades). All steps above passed again with it.
- **Not tested:** two different builds of the same version (`Upgrade` matches only older
  versions, so both should stay installed).
