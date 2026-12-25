// Asks Windows for what a handler gives for a file, and prints it: the handler's version, or what went wrong.
//
//     winstallertest_probe thumbnail|preview|menu|property <file>
//     winstallertest_probe class <clsid>
//     winstallertest_probe hold <dll>        loads the DLL and keeps it until standard input ends
//     winstallertest_probe listen            counts "associations changed" messages until standard input ends

#include <windows.h>

#include <objbase.h>
#include <propkey.h>
#include <propsys.h>
#include <propvarutil.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shobjidl.h>
#include <thumbcache.h>
#include <wrl/client.h>

#include <cstdio>
#include <stdexcept>
#include <string>

using Microsoft::WRL::ComPtr;

namespace {

constexpr const wchar_t* kPrefix = L"winstaller test ";

void check(HRESULT result, const char* what) {
    if (FAILED(result)) {
        char code[16];
        std::snprintf(code, sizeof(code), "0x%08lX", static_cast<unsigned long>(result));
        throw std::runtime_error(std::string(what) + " failed: " + code);
    }
}

std::wstring withoutPrefix(const std::wstring& text) {
    const std::wstring prefix = kPrefix;
    return text.compare(0, prefix.size(), prefix) == 0 ? text.substr(prefix.size()) : L"not ours: " + text;
}

std::wstring thumbnail(const wchar_t* file) {
    ComPtr<IShellItemImageFactory> factory;
    check(::SHCreateItemFromParsingName(file, nullptr, IID_PPV_ARGS(&factory)), "SHCreateItemFromParsingName");
    HBITMAP bitmap = nullptr;
    check(factory->GetImage({96, 96}, SIIGBF_THUMBNAILONLY, &bitmap), "GetImage");
    const HDC screen = ::CreateCompatibleDC(nullptr);
    const HGDIOBJ before = ::SelectObject(screen, bitmap);
    const COLORREF colour = ::GetPixel(screen, 48, 48);
    ::SelectObject(screen, before);
    ::DeleteDC(screen);
    ::DeleteObject(bitmap);
    if (GetRValue(colour) > 200 && GetBValue(colour) < 50) {
        return L"1.0.0";
    }
    return GetBValue(colour) > 200 && GetRValue(colour) < 50 ? L"1.1.0" : L"another colour: " + std::to_wstring(colour);
}

std::wstring titleOf(IPropertyStore* store) {
    PROPVARIANT value;
    check(store->GetValue(PKEY_Title, &value), "GetValue");
    const std::wstring title = ::PropVariantToStringWithDefault(value, L"no title");
    ::PropVariantClear(&value);
    return withoutPrefix(title);
}

std::wstring property(const wchar_t* file) {
    ComPtr<IPropertyStore> store;
    check(::SHGetPropertyStoreFromParsingName(file, nullptr, GPS_DEFAULT, IID_PPV_ARGS(&store)), "SHGetPropertyStoreFromParsingName");
    return titleOf(store.Get());
}

std::wstring classVersion(const wchar_t* text) {
    CLSID clsid;
    check(::CLSIDFromString(text, &clsid), "CLSIDFromString");
    ComPtr<IPropertyStore> store;
    check(::CoCreateInstance(clsid, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&store)), "CoCreateInstance");
    return titleOf(store.Get());
}

std::wstring menu(const wchar_t* file) {
    ComPtr<IShellItem> item;
    check(::SHCreateItemFromParsingName(file, nullptr, IID_PPV_ARGS(&item)), "SHCreateItemFromParsingName");
    ComPtr<IContextMenu> commands;
    check(item->BindToHandler(nullptr, BHID_SFUIObject, IID_PPV_ARGS(&commands)), "BindToHandler");
    const HMENU popup = ::CreatePopupMenu();
    check(commands->QueryContextMenu(popup, 0, 1, 0x7FFF, CMF_NORMAL), "QueryContextMenu");
    std::wstring found;
    for (int i = 0; i < ::GetMenuItemCount(popup); ++i) {
        wchar_t text[256] = L"";
        ::GetMenuStringW(popup, static_cast<UINT>(i), text, 256, MF_BYPOSITION);
        if (std::wstring(text).compare(0, std::wstring(kPrefix).size(), kPrefix) == 0) {
            found += (found.empty() ? L"" : L" and ") + withoutPrefix(text);
        }
    }
    ::DestroyMenu(popup);
    return found.empty() ? L"no menu entry" : found;
}

std::wstring preview(const wchar_t* file) {
    wchar_t text[64] = L"";
    DWORD length = 64;
    check(::AssocQueryStringW(ASSOCF_NONE, ASSOCSTR_SHELLEXTENSION, ::PathFindExtensionW(file),
                              L"{8895b1c6-b41f-4c1c-a562-0d564250836f}", text, &length), "AssocQueryString");
    CLSID clsid;
    check(::CLSIDFromString(text, &clsid), "CLSIDFromString");
    ComPtr<IPreviewHandler> handler;
    check(::CoCreateInstance(clsid, nullptr, CLSCTX_LOCAL_SERVER, IID_PPV_ARGS(&handler)), "CoCreateInstance in Prevhost.exe");
    ComPtr<IInitializeWithStream> initialize;
    check(handler.As(&initialize), "IInitializeWithStream");
    ComPtr<IStream> stream;
    check(::SHCreateStreamOnFileEx(file, STGM_READ | STGM_SHARE_DENY_NONE, 0, FALSE, nullptr, &stream), "SHCreateStreamOnFileEx");
    check(initialize->Initialize(stream.Get(), STGM_READ), "Initialize");
    const HWND window = ::CreateWindowExW(0, L"STATIC", L"", WS_OVERLAPPEDWINDOW, 0, 0, 300, 200, nullptr, nullptr, nullptr, nullptr);
    const RECT place{0, 0, 200, 100};
    check(handler->SetWindow(window, &place), "SetWindow");
    check(handler->DoPreview(), "DoPreview");
    const HWND child = ::GetWindow(window, GW_CHILD);
    wchar_t shown[256] = L"no window";
    if (child != nullptr) {
        ::SendMessageTimeoutW(child, WM_GETTEXT, 256, reinterpret_cast<LPARAM>(shown), SMTO_ABORTIFHUNG, 5000, nullptr);
    }
    handler->Unload();
    ::DestroyWindow(window);
    return withoutPrefix(shown);
}

// Standard input is a pipe from the test; it ends when the test closes it.
DWORD WINAPI waitForEnd(void* thread) {
    char ignored;
    DWORD read = 0;
    while (::ReadFile(::GetStdHandle(STD_INPUT_HANDLE), &ignored, 1, &read, nullptr) && read != 0) {
    }
    if (thread != nullptr) {
        ::PostThreadMessageW(*static_cast<DWORD*>(thread), WM_QUIT, 0, 0);
    }
    return 0;
}

std::wstring hold(const wchar_t* dll) {
    if (::LoadLibraryW(dll) == nullptr) {
        throw std::runtime_error("LoadLibrary failed: " + std::to_string(::GetLastError()));
    }
    std::wprintf(L"ready\n");
    std::fflush(stdout);
    waitForEnd(nullptr);
    return L"released";
}

int messages = 0;

LRESULT CALLBACK onMessage(HWND window, UINT message, WPARAM wide, LPARAM low) {
    if (message == WM_APP) {
        ++messages;
        return 0;
    }
    return ::DefWindowProcW(window, message, wide, low);
}

std::wstring listen() {
    WNDCLASSW type{};
    type.lpfnWndProc = onMessage;
    type.lpszClassName = L"winstallertest_probe";
    ::RegisterClassW(&type);
    const HWND window = ::CreateWindowExW(0, type.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
    PIDLIST_ABSOLUTE desktop = nullptr;
    check(::SHGetKnownFolderIDList(FOLDERID_Desktop, 0, nullptr, &desktop), "SHGetKnownFolderIDList");
    const SHChangeNotifyEntry entry{desktop, TRUE};
    const ULONG registration = ::SHChangeNotifyRegister(window, SHCNRF_ShellLevel, SHCNE_ASSOCCHANGED, WM_APP, 1, &entry);
    if (registration == 0) {
        throw std::runtime_error("SHChangeNotifyRegister failed");
    }
    std::wprintf(L"ready\n");
    std::fflush(stdout);
    DWORD thread = ::GetCurrentThreadId();
    const HANDLE waiter = ::CreateThread(nullptr, 0, waitForEnd, &thread, 0, nullptr);
    MSG message;
    while (::GetMessageW(&message, nullptr, 0, 0) > 0) {
        ::DispatchMessageW(&message);
    }
    ::WaitForSingleObject(waiter, 1000);
    ::SHChangeNotifyDeregister(registration);
    ::ILFree(desktop);
    return std::to_wstring(messages);
}

}  // namespace

int wmain(int count, wchar_t** arguments) {
    const std::wstring kind = count > 1 ? arguments[1] : L"";
    if (count != (kind == L"listen" ? 2 : 3)) {
        std::printf("wrong arguments\n");
        return 2;
    }
    int code = 0;
    if (FAILED(::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) {
        return 2;
    }
    try {
        const std::wstring result = kind == L"thumbnail" ? thumbnail(arguments[2])
                                    : kind == L"preview" ? preview(arguments[2])
                                    : kind == L"menu"    ? menu(arguments[2])
                                    : kind == L"property" ? property(arguments[2])
                                    : kind == L"class"   ? classVersion(arguments[2])
                                    : kind == L"hold"    ? hold(arguments[2])
                                    : kind == L"listen"  ? listen()
                                                         : L"unknown command";
        std::wprintf(L"%ls\n", result.c_str());
    } catch (const std::exception& error) {
        std::printf("%s\n", error.what());
        code = 1;
    }
    ::CoUninitialize();
    return code;
}
