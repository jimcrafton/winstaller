#pragma once

namespace winstaller {

// The file `winstaller init` writes. It doesn't build until the author has filled in "id" and "publisher": an example
// id that reached a release could never be changed again.
extern const char* const kStarterConfig;

}  // namespace winstaller
