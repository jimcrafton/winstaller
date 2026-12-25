// Draws the shapes that the plugins know. A click shows the next one.

#include <windows.h>

#include <shellapi.h>

#include <filesystem>
#include <string>

#include "shape_core.h"

namespace {

int shape = 0;

void paint(HWND window) {
    PAINTSTRUCT painting;
    const HDC screen = ::BeginPaint(window, &painting);
    RECT area;
    ::GetClientRect(window, &area);
    const int half = (area.right < area.bottom ? area.right : area.bottom) / 2 - 30;
    constexpr int kPoints = 400;
    const HPEN pen = ::CreatePen(PS_SOLID, 4, RGB(30, 90, 200));
    const HGDIOBJ before = ::SelectObject(screen, pen);
    for (int i = 0; i < kPoints && shapeCount() > 0; ++i) {
        double x = 0;
        double y = 0;
        shapePointAt(shape, i, kPoints, &x, &y);
        const int left = area.right / 2 + static_cast<int>(x * half);
        const int top = area.bottom / 2 + static_cast<int>(y * half);
        if (i == 0) {
            ::MoveToEx(screen, left, top, nullptr);
        } else {
            ::LineTo(screen, left, top);
        }
    }
    ::SelectObject(screen, before);
    ::DeleteObject(pen);
    const std::wstring text = shapeCount() > 0 ? std::wstring(shapeName(shape)) + L" - click for the next shape" : L"no plugins found";
    ::TextOutW(screen, 10, 10, text.c_str(), static_cast<int>(text.size()));
    ::EndPaint(window, &painting);
}

LRESULT CALLBACK onMessage(HWND window, UINT message, WPARAM wide, LPARAM low) {
    switch (message) {
        case WM_PAINT:
            paint(window);
            return 0;
        case WM_LBUTTONDOWN:
            if (shapeCount() > 0) {
                shape = (shape + 1) % shapeCount();
                ::InvalidateRect(window, nullptr, TRUE);
            }
            return 0;
        case WM_DESTROY:
            ::PostQuitMessage(0);
            return 0;
        default:
            return ::DefWindowProcW(window, message, wide, low);
    }
}

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int showCommand) {
    // Explorer passes the full path of the drawing that was double-clicked.
    std::wstring title = L"Shape Studio";
    int count = 0;
    wchar_t** const arguments = ::CommandLineToArgvW(::GetCommandLineW(), &count);
    if (arguments != nullptr && count > 1 && shapeInFile(arguments[1]) >= 0) {
        shape = shapeInFile(arguments[1]);
        title = std::filesystem::path(arguments[1]).filename().wstring() + L" - " + title;
    }
    ::LocalFree(arguments);

    WNDCLASSW type{};
    type.style = CS_HREDRAW | CS_VREDRAW;
    type.lpfnWndProc = onMessage;
    type.hInstance = instance;
    type.hIcon = ::LoadIconW(instance, MAKEINTRESOURCEW(1));
    type.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
    type.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    type.lpszClassName = L"ShapeStudio";
    ::RegisterClassW(&type);
    ::ShowWindow(::CreateWindowExW(0, type.lpszClassName, title.c_str(), WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 600,
                                   600, nullptr, nullptr, instance, nullptr), showCommand);
    MSG message;
    while (::GetMessageW(&message, nullptr, 0, 0) > 0) {
        ::DispatchMessageW(&message);
    }
    return 0;
}
