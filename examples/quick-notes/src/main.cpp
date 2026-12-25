// A small note editor: one window, a File menu, and a menu with the templates that ship beside the program.

#include <windows.h>

#include <commdlg.h>
#include <shellapi.h>

#include <string>
#include <vector>

#include "note_file.h"
#include "templates.h"

namespace {

enum Command : UINT { kOpen = 1, kSave, kHelp, kFirstTemplate = 100 };

HWND edit = nullptr;
std::filesystem::path current;   // the open note; empty for a new one
std::vector<std::filesystem::path> templates;

void show(HWND window, const std::filesystem::path& note, const std::wstring& text) {
    current = note;
    ::SetWindowTextW(edit, text.c_str());
    ::SetWindowTextW(window, ((note.empty() ? L"New note" : note.filename().wstring()) + L" - Quick Notes").c_str());
}

std::filesystem::path askForFile(HWND window, bool save) {
    wchar_t name[32768] = L"";
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = window;
    dialog.lpstrFilter = L"Quick Notes (*.qnote)\0*.qnote\0All files\0*.*\0";
    dialog.lpstrFile = name;
    dialog.nMaxFile = 32768;
    dialog.lpstrDefExt = L"qnote";
    dialog.Flags = save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST;
    return (save ? ::GetSaveFileNameW(&dialog) : ::GetOpenFileNameW(&dialog)) ? name : L"";
}

void saveCurrent(HWND window) {
    const std::filesystem::path file = current.empty() ? askForFile(window, true) : current;
    if (file.empty()) {
        return;
    }
    std::wstring text(static_cast<std::size_t>(::GetWindowTextLengthW(edit)) + 1, L'\0');
    text.resize(static_cast<std::size_t>(::GetWindowTextW(edit, text.data(), static_cast<int>(text.size()))));
    if (saveNote(file, text)) {
        show(window, file, text);
    } else {
        ::MessageBoxW(window, L"The note can't be saved there.", L"Quick Notes", MB_ICONWARNING);
    }
}

LRESULT CALLBACK onMessage(HWND window, UINT message, WPARAM wide, LPARAM low) {
    switch (message) {
        case WM_SIZE:
            ::MoveWindow(edit, 0, 0, LOWORD(low), HIWORD(low), TRUE);
            return 0;
        case WM_SETFOCUS:
            ::SetFocus(edit);
            return 0;
        case WM_COMMAND: {
            const UINT command = LOWORD(wide);
            if (low != 0) {
                break;   // from the edit control
            }
            if (command == kOpen) {
                const std::filesystem::path file = askForFile(window, false);
                if (!file.empty()) {
                    show(window, file, loadNote(file));
                }
            } else if (command == kSave) {
                saveCurrent(window);
            } else if (command == kHelp) {
                ::ShellExecuteW(window, L"open", (installFolder() / "help/index.html").c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            } else if (command >= kFirstTemplate && command - kFirstTemplate < templates.size()) {
                show(window, {}, loadNote(templates[command - kFirstTemplate]));
            }
            return 0;
        }
        case WM_DESTROY:
            ::PostQuitMessage(0);
            return 0;
        default:
            break;
    }
    return ::DefWindowProcW(window, message, wide, low);
}

HMENU makeMenu() {
    const HMENU file = ::CreatePopupMenu();
    ::AppendMenuW(file, MF_STRING, kOpen, L"&Open...");
    ::AppendMenuW(file, MF_STRING, kSave, L"&Save");
    const HMENU fromTemplate = ::CreatePopupMenu();
    for (std::size_t i = 0; i < templates.size(); ++i) {
        ::AppendMenuW(fromTemplate, MF_STRING, kFirstTemplate + i, templates[i].stem().c_str());
    }
    const HMENU menu = ::CreateMenu();
    ::AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(file), L"&File");
    ::AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(fromTemplate), L"&New from template");
    ::AppendMenuW(menu, MF_STRING, kHelp, L"&Help");
    return menu;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int showCommand) {
    templates = noteTemplates();
    WNDCLASSW type{};
    type.lpfnWndProc = onMessage;
    type.hInstance = instance;
    type.hIcon = ::LoadIconW(instance, MAKEINTRESOURCEW(1));
    type.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
    type.lpszClassName = L"QuickNotes";
    ::RegisterClassW(&type);
    const HWND window = ::CreateWindowExW(0, type.lpszClassName, L"New note - Quick Notes", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT,
                                          CW_USEDEFAULT, 640, 480, nullptr, makeMenu(), instance, nullptr);
    edit = ::CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL, 0, 0, 0, 0,
                             window, nullptr, instance, nullptr);

    // Explorer passes the full path of the note that was double-clicked.
    int count = 0;
    wchar_t** const arguments = ::CommandLineToArgvW(::GetCommandLineW(), &count);
    if (arguments != nullptr && count > 1) {
        show(window, arguments[1], loadNote(arguments[1]));
    }
    ::LocalFree(arguments);

    ::ShowWindow(window, showCommand);
    MSG message;
    while (::GetMessageW(&message, nullptr, 0, 0) > 0) {
        ::TranslateMessage(&message);
        ::DispatchMessageW(&message);
    }
    return 0;
}
