// The test product's program. Alone it prints its version. Opened with a document, it writes the arguments it got to
// "<document>.opened", one on each line, so that a test can see what Windows passes to it.

#include <filesystem>
#include <fstream>
#include <iostream>

int wmain(int count, wchar_t** arguments) {
    if (count > 1) {
        std::ofstream out(std::filesystem::path(std::wstring(arguments[1]) + L".opened"), std::ios::binary);
        for (int i = 1; i < count; ++i) {
            out << std::filesystem::path(arguments[i]).u8string() << "\n";
        }
        return out.good() ? 0 : 1;
    }
    std::cout << TEST_MAJOR << '.' << TEST_MINOR << ".0\n";
    return 0;
}
