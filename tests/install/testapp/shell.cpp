// The Explorer handlers the install tests install. Each one shows the DLL's version in its own way: the thumbnail by its
// colour, the others as text. One class does everything, so any CLSID gives the same object.

#include <windows.h>

#include <objbase.h>
#include <propkey.h>
#include <propsys.h>
#include <propvarutil.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shobjidl.h>
#include <thumbcache.h>

#include <atomic>
#include <new>

#include "version.h"

namespace {

std::atomic<long> objects{0};
HINSTANCE module = nullptr;

// Owned by its COM references.
class Handler : public IInitializeWithStream, public IThumbnailProvider, public IPreviewHandler, public IObjectWithSite,
                public IShellExtInit, public IContextMenu, public IPropertyStore {
public:
    Handler() { ++objects; }
    virtual ~Handler() {
        if (site_ != nullptr) {
            site_->Release();
        }
        --objects;
    }

    IFACEMETHODIMP QueryInterface(REFIID id, void** out) override {
        static const QITAB kInterfaces[] = {
            QITABENT(Handler, IInitializeWithStream), QITABENT(Handler, IThumbnailProvider), QITABENT(Handler, IPreviewHandler),
            QITABENT(Handler, IObjectWithSite), QITABENT(Handler, IShellExtInit), QITABENT(Handler, IContextMenu),
            QITABENT(Handler, IPropertyStore), {nullptr, 0}};
        return ::QISearch(this, kInterfaces, id, out);
    }
    IFACEMETHODIMP_(ULONG) AddRef() override { return ++references_; }
    IFACEMETHODIMP_(ULONG) Release() override {
        const ULONG left = --references_;
        if (left == 0) {
            delete this;
        }
        return left;
    }

    IFACEMETHODIMP Initialize(IStream*, DWORD) override { return S_OK; }

    // Red for 1.0.0, blue for 1.1.0.
    IFACEMETHODIMP GetThumbnail(UINT size, HBITMAP* bitmap, WTS_ALPHATYPE* alpha) override {
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(info.bmiHeader);
        info.bmiHeader.biWidth = static_cast<LONG>(size);
        info.bmiHeader.biHeight = -static_cast<LONG>(size);
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        void* bits = nullptr;
        *bitmap = ::CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (*bitmap == nullptr) {
            return E_OUTOFMEMORY;
        }
        for (UINT i = 0; i < size * size; ++i) {
            static_cast<DWORD*>(bits)[i] = TEST_MINOR == 0 ? 0xFFFF0000 : 0xFF0000FF;
        }
        *alpha = WTSAT_RGB;
        return S_OK;
    }

    IFACEMETHODIMP SetWindow(HWND parent, const RECT* place) override {
        parent_ = parent;
        return SetRect(place);
    }
    IFACEMETHODIMP SetRect(const RECT* place) override {
        place_ = *place;
        return S_OK;
    }
    IFACEMETHODIMP DoPreview() override {
        window_ = ::CreateWindowExW(0, L"STATIC", L"winstaller test " TEST_VERSION, WS_CHILD | WS_VISIBLE, place_.left, place_.top,
                                    place_.right - place_.left, place_.bottom - place_.top, parent_, nullptr, module, nullptr);
        return window_ != nullptr ? S_OK : HRESULT_FROM_WIN32(::GetLastError());
    }
    IFACEMETHODIMP Unload() override {
        if (window_ != nullptr) {
            ::DestroyWindow(window_);
            window_ = nullptr;
        }
        return S_OK;
    }
    IFACEMETHODIMP SetFocus() override { return S_OK; }
    IFACEMETHODIMP QueryFocus(HWND* window) override {
        *window = ::GetFocus();
        return S_OK;
    }
    IFACEMETHODIMP TranslateAccelerator(MSG*) override { return S_FALSE; }

    IFACEMETHODIMP SetSite(IUnknown* site) override {
        if (site != nullptr) {
            site->AddRef();
        }
        if (site_ != nullptr) {
            site_->Release();
        }
        site_ = site;
        return S_OK;
    }
    IFACEMETHODIMP GetSite(REFIID id, void** out) override {
        *out = nullptr;
        return site_ != nullptr ? site_->QueryInterface(id, out) : E_FAIL;
    }

    IFACEMETHODIMP Initialize(PCIDLIST_ABSOLUTE, IDataObject*, HKEY) override { return S_OK; }
    IFACEMETHODIMP QueryContextMenu(HMENU menu, UINT index, UINT first, UINT, UINT) override {
        ::InsertMenuW(menu, index, MF_BYPOSITION | MF_STRING, first, L"winstaller test " TEST_VERSION);
        return MAKE_HRESULT(SEVERITY_SUCCESS, FACILITY_NULL, 1);
    }
    IFACEMETHODIMP InvokeCommand(CMINVOKECOMMANDINFO*) override { return E_NOTIMPL; }
    IFACEMETHODIMP GetCommandString(UINT_PTR, UINT, UINT*, CHAR*, UINT) override { return E_NOTIMPL; }

    IFACEMETHODIMP GetCount(DWORD* count) override {
        *count = 1;
        return S_OK;
    }
    IFACEMETHODIMP GetAt(DWORD, PROPERTYKEY* key) override {
        *key = PKEY_Title;
        return S_OK;
    }
    IFACEMETHODIMP GetValue(REFPROPERTYKEY key, PROPVARIANT* value) override {
        PropVariantInit(value);
        return IsEqualPropertyKey(key, PKEY_Title) ? ::InitPropVariantFromString(L"winstaller test " TEST_VERSION, value) : S_OK;
    }
    IFACEMETHODIMP SetValue(REFPROPERTYKEY, REFPROPVARIANT) override { return STG_E_ACCESSDENIED; }
    IFACEMETHODIMP Commit() override { return STG_E_ACCESSDENIED; }

private:
    std::atomic<ULONG> references_{1};
    IUnknown* site_ = nullptr;
    HWND parent_ = nullptr;
    HWND window_ = nullptr;
    RECT place_{};
};

// Makes Handlers; one static object, so its references aren't counted.
class Factory : public IClassFactory {
public:
    virtual ~Factory() = default;
    IFACEMETHODIMP QueryInterface(REFIID id, void** out) override {
        *out = id == IID_IUnknown || id == IID_IClassFactory ? this : nullptr;
        return *out != nullptr ? S_OK : E_NOINTERFACE;
    }
    IFACEMETHODIMP_(ULONG) AddRef() override { return 2; }
    IFACEMETHODIMP_(ULONG) Release() override { return 1; }
    IFACEMETHODIMP CreateInstance(IUnknown* outer, REFIID id, void** out) override {
        *out = nullptr;
        if (outer != nullptr) {
            return CLASS_E_NOAGGREGATION;
        }
        Handler* const handler = new (std::nothrow) Handler;
        if (handler == nullptr) {
            return E_OUTOFMEMORY;
        }
        const HRESULT result = handler->QueryInterface(id, out);
        handler->Release();
        return result;
    }
    IFACEMETHODIMP LockServer(BOOL lock) override {
        objects += lock ? 1 : -1;
        return S_OK;
    }
};

}  // namespace

STDAPI DllGetClassObject(REFCLSID, REFIID id, void** out) {
    static Factory factory;
    return factory.QueryInterface(id, out);
}

STDAPI DllCanUnloadNow() {
    return objects == 0 ? S_OK : S_FALSE;
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD, void*) {
    module = instance;
    return TRUE;
}
