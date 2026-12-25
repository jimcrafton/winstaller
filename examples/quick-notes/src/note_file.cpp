#include "note_file.h"

#include <windows.h>

#include <fstream>
#include <iterator>

std::wstring loadNote(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    const std::string bytes{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    std::wstring wide(static_cast<std::size_t>(::MultiByteToWideChar(CP_UTF8, 0, bytes.data(), static_cast<int>(bytes.size()), nullptr, 0)), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, bytes.data(), static_cast<int>(bytes.size()), wide.data(), static_cast<int>(wide.size()));

    std::wstring text;   // an edit control wants "\r\n"
    for (const wchar_t c : wide) {
        if (c == L'\n') {
            text += L"\r\n";
        } else if (c != L'\r') {
            text += c;
        }
    }
    return text;
}

bool saveNote(const std::filesystem::path& file, const std::wstring& text) {
    std::string bytes(static_cast<std::size_t>(::WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr)), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), bytes.data(), static_cast<int>(bytes.size()), nullptr, nullptr);
    std::ofstream out(file, std::ios::binary);
    out << bytes;
    out.close();
    return out.good();
}
