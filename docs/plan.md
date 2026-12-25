# winstaller — design plan

*Drafted 2026-12-21. Feature 40 in the cpp_codetools roadmap. `winstaller build` makes an MSI
from a config. Progress is in `docs/ms-1.md` to `docs/ms-3.md`.*

A small Windows command-line tool that turns a folder and a short JSON5 file into a correct MSI. It supports a fixed
subset of Windows Installer, chosen so the author never sees a GUID, a component rule or an install sequence.

Points marked **(verify)** come from general MSI knowledge and need checking against the Windows Installer docs or a
test before code relies on them.

## Decisions

| Decision | Why |
|---|---|
| Own repo, separate from cpp_codetools | Useful on its own; builds without cpp_codetools' from-source LLVM |
| C++17 for the tool, Python for the install tests | One small exe with no runtime, and direct access to `msi.dll` and `cabinet.dll`. The tests never ship |
| No WiX, as a dependency or as a model | Too hard to use, poorly documented |
| Subset of MSI only | Most of MSI's difficulty is in parts a normal app doesn't need |
| COM and shell integration are in v1 | Thumbnails and previews matter for content-creation apps; it's only registry rows |
| Services are in v1, limited | Two tables; Windows Installer does the work |
| No custom actions in v1 | See "Custom actions" |
| No drivers | Too much |
| No raw-table escape hatch in the config | It is how the tool would grow back into WiX |
| Signing is supported, never required to build | See "Signing" |

## Config

```json5
{
  id: "com.example.curvy",          // identity: never changes after the first release
  name: "Curvy",
  version: "1.2.0",                 // three numbers
  publisher: "Example",
  source: "build/staging",          // everything in here ships
  exclude: ["**/*.pdb"],
  scope: "user",                    // or "machine"
  icon: "res/app.ico",

  shortcuts: [{ name: "Curvy", target: "bin/curvy.exe", in: "startMenu" }],
  fileTypes: [{ ext: ".curvy", name: "Curvy Document", open: "bin/curvy.exe" }],
  path: ["bin"],
  registry: [{ key: "Software/Example/Curvy", name: "InstallDir", value: "{app}" }],

  shell: [
    { kind: "thumbnail", ext: ".curvy", dll: "bin/curvyshell.dll", clsid: "{...}" },
    { kind: "preview",   ext: ".curvy", dll: "bin/curvyshell.dll", clsid: "{...}" },
  ],
  com: [{ clsid: "{...}", dll: "bin/other.dll", threading: "Apartment" }],

  services: [                       // scope: "machine" only
    { name: "CurvySync", display: "Curvy Sync", exe: "bin/curvysync.exe",
      account: "LocalService", start: "auto" },
  ],
}
```

- `source` is normally filled by `cmake --install <build> --prefix build/staging`. A bob project or any other build can
  fill it too; the tool knows nothing about CMake.
- Registry entries follow the scope (HKCU or HKLM); the config doesn't choose a hive.
- `{app}` in a registry value is the install folder. It ends in a backslash, and a slash right after `{app}` is dropped.
  All other text is literal. `{` and `}` are escaped like `[` and `]`: otherwise Windows Installer drops them around
  escaped brackets (checked with `MsiFormatRecord`).
- The CPU architecture is not configured. It is read from the programs and DLLs the config names (`shortcuts`, `fileTypes`,
  `shell`, `com`, `services`), which must agree. Other shipped files can be anything: a bundled Python holds launchers for several CPUs. If the config names
  no program, all shipped executables must agree.
- Unknown keys are errors, with a suggestion. A published JSON Schema (`schema/`) drives editors and GUIs; a config can
  name it with `"$schema"`, which is ignored. A unit test compares its keys with the config reader's.
- Parser: `lex` from cpp_codetools (`lexer_base`, `json5_lexer`, `json5_ast`, `json5_parser`), copied in at MS-1. It uses
  only the standard library and reports line and column.

## Command line

| Command | Does |
|---|---|
| `init [app.json5]` | Writes a starter config. It has no example `id`, so that none reaches a release |
| `build app.json5 [--set version=1.2.1] [--out x.msi] [--sign-command "..."]` | Builds the MSI |
| `validate app.msi` | Runs the Windows SDK's standard checks (ICE) |
| `inspect app.msi` | Lists the contents as text or JSON |
| `diff old.msi new.msi` | Finds upgrade problems between two releases |

`--json` emits one JSON object per line for progress and diagnostics: code, severity, message, config file, line, column.
Exit codes: 0 success, 1 problems in the input, 2 internal failure. cpp_codetools runs the exe through `build::Process`
and fills Problems; it doesn't link the library.

Shape: a static library (`config` → `model` → `writer`) and a thin exe. `config` and `model` are plain C++ and testable
anywhere. Only `writer`, `validate`, `inspect` and `diff` use `msi.dll` / `cabinet.dll`.

## Tables written

| Piece | Tables |
|---|---|
| Files and folders | `Directory`, `Component`, `File`, `Media`, `MsiFileHash` |
| One hidden feature | `Feature`, `FeatureComponents` |
| Shortcuts, icon | `Shortcut`, `Icon` |
| File types, COM, shell handlers, registry | `Registry` |
| PATH | `Environment` |
| Upgrade, downgrade block | `Upgrade`, `LaunchCondition` |
| Clean uninstall | `RemoveFile` |
| Services | `ServiceInstall`, `ServiceControl` |
| Identity, scope, steps | `Property`, `InstallExecuteSequence`, `InstallUISequence` |

19 tables, plus the boilerplate `_Validation` table that the ICE checks need. The CAB is embedded in the MSI.

The tables use the UTF-8 code page (65001). Without one, a new database silently damages names outside ASCII. Costing and
ICE accept it. The summary information stays at 1252: with UTF-8, Windows Installer reads its texts back as empty.

## Rules the tool applies

**Identity** (`src/guid.cpp`, frozen)
- Upgrade code = UUID v5 of `id`. Product code and package code are new for every build.
- One component per file, the file being its key path. Component GUID = UUID v5 of `id`, scope and the installed path,
  without the architecture (see Upgrades). The same path keeps its GUID between releases; a moved file gets a new one. Slash direction and ASCII
  letter case don't matter.
- Each shortcut has its own component, with a registry value as key path. Checked in MS-0: ICE43 reports an error
  without it.
  - Component GUID: the rule above, with `shortcut:<folder>/<name>.lnk` as the path, for example
    `shortcut:startMenu/Hello.lnk`. `:` can't occur in a file name, so it never clashes with a file.
  - Key path: `HKCU\Software\winstaller\<id>`, value `shortcut:<folder>/<name>.lnk` = 1. Frozen with the GUID.
- Each file type, PATH folder and registry value also has its own component. The same GUID rule applies, with the path
  `fileType:<ext>`, `path:<name>/<folder>` or `registry:<key>/<name>`. In `path:`, `<name>` is the product's name, because it
  decides the real folder; for the install folder itself the path is `path:<name>`.
- For an x86 app in `machine` scope, `x86:` goes in front of `folder:`, `path:` and `registry:`, because its Program Files
  folder and its view of `HKLM\Software` are its own. Not for registry keys that x86 and 64-bit programs share: with two
  GUIDs, removing the old version would delete the new one's value. `isSharedMachineKey` in `src/package_model.cpp` lists
  them, from [Microsoft's table](https://learn.microsoft.com/en-us/windows/win32/winprog64/shared-registry-keys). x64 and
  Arm64 share everything.
  - In `user` scope an x86 app shares everything except `HKCU\Software\Classes\CLSID`, `Interface`, `DirectShow`,
    `Media Type` and `MediaFoundation`, which have a 32-bit part in the same table. Only `registry:` entries there get `x86:`
    (`hasX86View`). Settled with the user on 2026-12-25, before any such package had shipped; frozen like the rest.
- COM classes and handlers (MS-3) have a component each, with these GUID paths. Everything in one follows from its path:
  - `com:{CLSID}`: the class, its DLL and threading model. `x86:` goes in front for an x86 app, in both scopes.
  - `shell:thumbnail/<ext>`, `shell:preview/<ext>`, `shell:property/<ext>`, `shell:contextMenu/<ext>/{CLSID}`: what connects the
    extension to the class. The CLSID is in the last one because it is the registry key's name.
  - `previewHandler:{CLSID}`: the class's AppID and its entry in the list of preview handlers.
- A service has no component of its own: Windows Installer wants it in the component of its exe.

**Versions** (`src/product_version.cpp`)
- Three numbers, at most 255.255.65535. Windows Installer ignores a fourth, so a fourth non-zero number is an error.

**Upgrades**
- Every release is a major upgrade: the old version is removed, then the new one is installed. Another build of the same
  version counts as an upgrade too, so rebuilding never leaves two entries in Installed Apps.
- The old version is removed **after** the new one is installed (`RemoveExistingProducts` just after `InstallFinalize`).
  Checked 2026-12-21 (`tests/install/test_failed_upgrade.py`, `user` scope): an upgrade with a damaged cabinet leaves the
  old version installed, registered and working.
  - Removing it inside the transaction, just after `InstallInitialize`, failed that test: the rollback restored the files
    but not most of the registration. The app was gone from Installed Apps and a later uninstall left files behind.
  - Both versions are installed for a moment, and what they share survives only because the component GUIDs match. So a
    component's GUID must decide everything the component holds: which file, or which registry keys and value names.
    Examples: a file type's ProgId comes from `id` and `ext`, never from its display name; a PATH folder's GUID has the
    product's name in it, because the name decides the real folder.
  - A new product `name` is safe: the files move to the new folder and the old folder, shortcut and entry go away. Checked
    2026-12-22 (`tests/install/test_upgrades.py name`, `user` scope).
  - A new architecture is safe since 2026-12-22, when it was taken out of the component GUID. Before that, the upgrade
    reported success but deleted the new exe: the GUIDs differed and the path didn't (`test_upgrades.py architecture`).
    In `machine` scope an upgrade from x86 to x64 left the old folder, PATH entry and registry values behind until
    2026-12-24, when `x86:` was added to their GUID paths (see Identity). Checked in Windows Sandbox.
- `REINSTALLMODE=amus` makes every install replace all files. By default Windows Installer keeps an installed file with the
  same or a higher version. Checked with another build of the same version and with a lower file version
  (`test_upgrades.py rebuild` and `lower-file-version`).
- ICE warnings accepted because of these rules: ICE40 (`REINSTALLMODE` is set) and ICE61 (the same version is replaced).
- ICE60 is accepted for font files only: a font has a version but no language, and the
  [File table](https://learn.microsoft.com/en-us/windows/win32/msi/file-table) page says to leave the language empty. ICE60
  knows only fonts in the `Font` table, which an app's private fonts aren't in. It warns about needless copying during a
  repair, and `amus` copies every file anyway. For any other file, ICE60 is a bug to fix. (codetools ships 288 fonts.)
- Installing an older version over a newer one is blocked by a launch condition, with a clear message.
- **Scope change:** a per-user install and a per-machine install don't see each other, so switching `scope` between
  releases leaves both installed. Checked 2026-12-25 with `test_upgrades.py scope` in Windows Sandbox, from `user` to
  `machine`: both stay, each with its own entry in Installed Apps. `diff` reports it.
- **Known limit:** if PATH ended in `;` before the install, that `;` can be gone after the uninstall. The entries stay the
  same. Only Windows Installer's own PATH step touches it (seen in the log of the same test); the install tests ignore it.
- `diff` compares every file, folder, shortcut and setting by its real place: one that both versions have must keep its
  component GUID, or the upgrade deletes it, and one that only the old version has must not share a GUID with the new
  one, or it stays behind. It only takes packages made by winstaller.

**Scope**
- `user`: installs under the user's local programs folder, no elevation. `machine`: Program Files, elevated.
- One MSI has one scope. No choice at install time in v1.
- The install folder has a component of its own (GUID path `folder:<name>`, key path the folder itself). On repair and uninstall
  Windows Installer resets the per-user properties and finds a folder through the components directly in it. Without this
  component, an app with files only in subfolders was looked for in `C:\Program Files`: repair wrote wrong shortcut and
  registry paths, and uninstall left the PATH entry (seen 2026-12-22, `tests/install/test_install.py`).
- **Known limit, `machine` scope:** when another administrator uninstalls, the user who installed keeps
  `HKCU\Software\winstaller\<id>`, with one small value per shortcut. ICE43 wants a shortcut's key path in HKCU, and the
  uninstall removes it only for the user who runs it. The shortcut itself goes away. A key path in HKLM would be an ICE43
  error in every package with a shortcut. Accepted 2026-12-24 (`tests/install/test_second_user.py`).
- `user` is `ALLUSERS=2` with `MSIINSTALLPERUSER=1`, installer version 500 (Windows Installer 5.0) and bit 3 (no elevation)
  of the Word Count summary property. `ProgramFiles64Folder` then resolves to `%LocalAppData%\Programs`. Checked in MS-0
  by running the costing actions on a package, without installing it.

**UI**
- Windows Installer's basic progress window. A nicer front end comes later as a separate `setup.exe` (newui) that runs
  the MSI underneath.

## COM and shell integration

- The tool writes the registry rows itself. It never runs `DllRegisterServer`: Windows Installer can't track or undo it.
- v1 kinds: `thumbnail`, `preview`, `contextMenu`, `property`, plus plain `com` classes.
- `property` handlers need `scope: "machine"`: Microsoft documents their list only under HKLM. The other kinds work in
  both scopes. Checked 2026-12-25 with `test_shell.py` in Windows Sandbox, in `user` scope as a standard user.
- Microsoft's page on the merged `HKEY_CLASSES_ROOT` says that a program with administrator rights ignores per-user classes
  if User Account Control is off. It doesn't say what happens when it is on. Seen in the Sandbox, where it is off: for an
  administrator with a restricted token, per-user previews worked, and thumbnails and menu entries didn't.
- Handlers are registered for the extension, not for the app's ProgID: winstaller doesn't make the app the default, so a
  handler on its ProgID would often not be used. `thumbnail` and `preview` go under `<ext>\ShellEx`, `contextMenu` under
  `SystemFileAssociations\<ext>\ShellEx`. Microsoft's pages only describe the ProgID. Checked with the same test, on an
  extension that belongs to another program.
- `shell` in an x86 package is an error, because a 64-bit Explorer can't load an x86 DLL.
- The registry rows go in the `Registry` table, not in `Class`. ICE33 used to warn about that; Microsoft calls those warnings
  obsolete, and the current checks don't give them.
- **Locked DLLs:** after a thumbnail, Windows keeps the DLL in a helper process for a few seconds, and Restart Manager doesn't
  close that one. An upgrade in that time, seen 2026-12-25 with `test_shell.py`:
  - `machine`: works, returns 3010 (restart needed), and the old thumbnail stays until the helper process ends.
  - `user`: fails with error 1310 and goes back to the old version, which keeps working. Without an administrator, Windows
    Installer can't leave the old file for the next restart. Trying again a little later works.
  - Advice in the README: a small separate DLL with the version in its file name. Checked with `test_shell.py new-name`: the
    upgrade works the first time in both scopes, without a restart, and the new handlers are used. Not tested in `user` scope
    while another program also has the DLL open.
- **Restart Manager** may close other programs that use a file being replaced, in a silent install without asking. A console
  program gets Ctrl+C. This is Windows Installer's default, for every package. In one Sandbox run it closed the test's program,
  in the next it left it open, probably because the helper process, which it can't close, had the DLL too.
- **Windows 11's main context menu:** classic handlers show only under "Show more options". The top level needs a signed
  package registered beside the app. Not in v1.
- Windows Installer tells Explorer itself that associations changed (`SHCNE_ASSOCCHANGED`), also for plain registry rows. Checked
  2026-12-25 with a listener in `test_shell.py`, on a package with a file type and handlers.

## Services

- `scope: "machine"` only. Accounts: `LocalService`, `NetworkService`, `LocalSystem`. No user accounts, so no passwords.
- Stopped before files are replaced, started after, removed on uninstall. `start: "manual"` isn't started, also not when it ran
  before an upgrade.
- The install fails if the service can't be created. A service that doesn't start in 30 seconds: **(verify)**.
- **In an upgrade, a service stays or goes with its exe's component**, and so with its exe's path. The same name with another exe
  path: removing the old version deletes the service. Another name with the same path: the old service stays. `diff` reports
  both as errors. Checked 2026-12-25 in Windows Sandbox (`test_services.py moved` and `renamed`). Changing name and path together
  is safe by the same rule, but not tested.
- A new account, display name or product name in an upgrade is applied to the existing service. Microsoft's pages don't say so;
  checked with `test_services.py upgrade` and `product-name`.
- Restart-on-failure rules are set by the service itself.

## Custom actions

Not in v1. With COM and services covered, what remains usually works better on the app's first run.

If a real app needs them, the manageable form is two hooks that run an exe the app ships, without requesting elevation,
and whose failure doesn't fail the install:

| Hook | When |
|---|---|
| `afterInstall` | After everything is committed |
| `beforeUninstall` | On a real uninstall, not during an upgrade |

Known weak spots: a hung exe hangs the installer, and it runs only for the person installing (or as SYSTEM in corporate
deployments). No elevated code in the middle of the install, ever.

## Signing

**Windows Installer doesn't require a signature.** An unsigned MSI installs. What it costs is trust: a strong SmartScreen
warning on downloaded files, "unknown publisher" on elevation, and possible blocking by Smart App Control or company
policy.

Options, checked 2026-12-21:

| Option | Cost | Notes |
|---|---|---|
| Azure Artifact Signing | ~$9.99/month | Individuals in the USA and Canada qualify. Default recommendation |
| Certificate from a CA (OV) | ~$150–300/year | Worldwide |
| Certum Open Source | ~€49/year (third-party report) | Open source projects only |
| SignPath Foundation | Free | Open source, by application. The publisher shown is SignPath Foundation |
| Microsoft Store, MSIX | Free | Microsoft signs it. MSI/EXE submitted to the Store must already be signed |
| Self-signed | Free | Testing, or machines you manage |

- **A certificate doesn't remove the SmartScreen warning at once.** The file shows a verified publisher, and reputation
  builds with downloads. EV certificates no longer skip this, so they aren't worth the extra price for it.
- Reputation can carry over between releases signed with the same trusted certificate. Unsigned files start from zero
  every release.

In the tool:
- `--sign-command` is a command template with a file placeholder. It runs on the app's own unsigned `.exe` and `.dll`
  files (on copies, before packing) and then on the finished MSI. Any signing service works.
- It is a command-line option, not a config key, so the project file holds no signing details. The tool never handles a
  key or password.
- Always timestamp; warn if the signature has no timestamp, since it would stop being valid when the certificate expires.
- Set the signature's description to the app name, so the elevation prompt shows it. Confirmed by the user
  2026-12-25; not tested here, and Microsoft's SignTool page doesn't say.
- Without `--sign-command`, `build` succeeds and prints one note that the MSI is unsigned.

Sources: [code signing options](https://learn.microsoft.com/en-us/windows/apps/package-and-deploy/code-signing-options),
[SmartScreen reputation](https://learn.microsoft.com/windows/apps/package-and-deploy/smartscreen-reputation),
[Store package requirements](https://learn.microsoft.com/en-us/windows/apps/publish/publish-your-app/msix/app-package-requirements),
[SignPath terms](https://signpath.org/terms).

## Milestones

| Step | Content | Done when |
|---|---|---|
| MS-0 | One exe, one shortcut, per-user, hard-coded model (`docs/ms-0.md` in the repo) | Install 1.0, upgrade to 1.1, uninstall; nothing left behind |
| MS-1 | JSON5 config, folder trees, both scopes, file types, PATH, registry, downgrade block | cpp_codetools itself installs from a config |
| MS-2 | `init`, `--json`, `validate`, `inspect`, `diff`, `--sign-command`, JSON Schema | ICE clean except the listed warnings; a changed scope is caught |
| MS-3 | COM, shell handlers, services | A thumbnail handler and a service survive an upgrade |
| MS-4 | cpp_codetools integration: Build Installer output choice, settings page | Built from the IDE, errors in Problems |
| Later | newui `setup.exe` front end, the two hooks, Windows 11 context menu package | On demand |

MS-0 includes the upgrade on purpose: it is the riskiest part.

## Testing

- **Model tests:** config in, expected rows out. No Windows Installer needed.
- **Round trip:** build, then `inspect --json` against a stored snapshot.
- **Real installs in a clean VM**, for both scopes: install, upgrade, repair, uninstall, failed upgrade. Python scripts
  compare files and registry before and after. Expect this to cost about as much as the code.
- Windows Sandbox is fine for a quick manual check; it needs Windows Pro or higher.

## Risks

- **A shipped mistake stays on users' machines.** Wrong component identity or a broken uninstall in 1.0 can't always be
  repaired by 1.1. GUID derivation must be final before the first public release.
- **Scope creep.** New requests go to the app's first run, or to Inno Setup.
- **CAB limits** on very large apps (file count, 2 GB). Split into several cabinets only when needed. **(verify)**

## Open questions

1. Licence.
2. Does `shell` add the version to the DLL's file name automatically, or only advise it? It matters in `user` scope: see Locked
   DLLs.
3. A key for files in the user's data folders? Today the app copies them when it starts (`examples/journal`), which keeps the
   user's changes and works for every user. An MSI would have to replace, skip or remove files that the user changed.

Settled: the VC++ runtime is left to the project's install rules, which ship its DLLs. winstaller adds nothing.
