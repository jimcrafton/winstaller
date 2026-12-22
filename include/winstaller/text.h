#pragma once

// UTF-8 to and from wide text: UTF-16 where wchar_t has 16 bits (Windows), UTF-32 elsewhere.

#include <string>
#include <string_view>

namespace winstaller {

bool isValidUtf8(std::string_view text);

// Throws std::runtime_error if the text is not valid UTF-8.
std::wstring toWide(std::string_view text);

// A broken surrogate pair becomes U+FFFD, as in Windows' own conversion.
std::string toUtf8(std::wstring_view text);

}  // namespace winstaller
