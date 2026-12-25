#include "winstaller/starter_config.h"

namespace winstaller {

const char* const kStarterConfig = R"({
  // Build the installer with: winstaller build <this file>

  // Fill this in, like "com.example.app". NEVER change it after the first release: Windows finds the
  // installed version by it, and an upgrade would install a second copy.
  id: "",
  name: "My App",                    // also the name of the install folder
  version: "1.0.0",                  // three numbers; --set version=1.2.3 replaces it
  publisher: "",                     // your name or your company's

  // Everything in this folder ships, except what "exclude" matches. Paths start at this file's folder.
  source: "build/staging",
  exclude: ["**/*.pdb"],

  scope: "user",                     // "machine" installs for everyone and needs an administrator

  // Paths below are inside "source". Remove the comment marks from what you need.
  // icon: "app.ico",                // the icon in Installed Apps; this path starts at this file's folder
  // shortcuts: [{ name: "My App", target: "bin/myapp.exe" }],
  // fileTypes: [{ ext: ".myapp", name: "My App Document", open: "bin/myapp.exe" }],
  // path: ["bin"],                  // folders to add to PATH
  // registry: [{ key: "Software/Example/My App", name: "InstallDir", value: "{app}" }],
  // com: [{ clsid: "{...}", dll: "bin/myclasses.dll" }],
  // shell: [{ kind: "thumbnail", ext: ".myapp", dll: "bin/myshell.dll", clsid: "{...}" }],
  // services: [{ name: "MyAppSync", exe: "bin/sync.exe", start: "auto" }],   // needs scope "machine"
}
)";

}  // namespace winstaller
