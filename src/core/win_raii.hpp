#pragma once

#include <windows.h>
#include <winhttp.h>
#include <wrl/client.h>

#include <memory>
#include <type_traits>
#include <utility>

namespace inex {

template <typename T>
using ComPtr = Microsoft::WRL::ComPtr<T>;

struct HandleCloser {
    void operator()(HANDLE h) const noexcept {
        if (h && h != INVALID_HANDLE_VALUE) {
            ::CloseHandle(h);
        }
    }
};
using UniqueHandle = std::unique_ptr<void, HandleCloser>;

struct RegKeyCloser {
    void operator()(HKEY h) const noexcept {
        if (h) {
            ::RegCloseKey(h);
        }
    }
};
using UniqueRegKey = std::unique_ptr<std::remove_pointer_t<HKEY>, RegKeyCloser>;

struct HInternetCloser {
    void operator()(HINTERNET h) const noexcept {
        if (h) {
            ::WinHttpCloseHandle(h);
        }
    }
};
using UniqueHInternet = std::unique_ptr<std::remove_pointer_t<HINTERNET>, HInternetCloser>;

struct IconDeleter {
    void operator()(HICON h) const noexcept {
        if (h) {
            ::DestroyIcon(h);
        }
    }
};
using UniqueIcon = std::unique_ptr<std::remove_pointer_t<HICON>, IconDeleter>;

struct MenuDeleter {
    void operator()(HMENU m) const noexcept {
        if (m) {
            ::DestroyMenu(m);
        }
    }
};
using UniqueMenu = std::unique_ptr<std::remove_pointer_t<HMENU>, MenuDeleter>;

struct BitmapDeleter {
    void operator()(HBITMAP b) const noexcept {
        if (b) {
            ::DeleteObject(b);
        }
    }
};
using UniqueBitmap = std::unique_ptr<std::remove_pointer_t<HBITMAP>, BitmapDeleter>;

struct DcDeleter {
    void operator()(HDC dc) const noexcept {
        if (dc) {
            ::DeleteDC(dc);
        }
    }
};
using UniqueDc = std::unique_ptr<std::remove_pointer_t<HDC>, DcDeleter>;

class ScreenDcGuard {
public:
    explicit ScreenDcGuard(HWND hwnd = nullptr) noexcept
        : hwnd_(hwnd), dc_(::GetDC(hwnd)) {}
    ~ScreenDcGuard() noexcept {
        if (dc_) {
            ::ReleaseDC(hwnd_, dc_);
        }
    }
    ScreenDcGuard(const ScreenDcGuard&) = delete;
    ScreenDcGuard& operator=(const ScreenDcGuard&) = delete;

    [[nodiscard]] HDC get() const noexcept { return dc_; }
    explicit operator bool() const noexcept { return dc_ != nullptr; }

private:
    HWND hwnd_{};
    HDC dc_{};
};

class GdiObjectSelector {
public:
    GdiObjectSelector(HDC dc, HGDIOBJ obj) noexcept
        : dc_(dc), prev_(dc && obj ? ::SelectObject(dc, obj) : nullptr) {}
    ~GdiObjectSelector() noexcept {
        if (dc_ && prev_) {
            ::SelectObject(dc_, prev_);
        }
    }
    GdiObjectSelector(const GdiObjectSelector&) = delete;
    GdiObjectSelector& operator=(const GdiObjectSelector&) = delete;

private:
    HDC dc_{};
    HGDIOBJ prev_{};
};

class ComInitGuard {
public:
    explicit ComInitGuard(DWORD coInit = COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE) noexcept {
        hr_ = ::CoInitializeEx(nullptr, coInit);
        initialized_ = (hr_ == S_OK || hr_ == S_FALSE);
    }
    ~ComInitGuard() noexcept {
        if (initialized_) {
            ::CoUninitialize();
        }
    }
    ComInitGuard(const ComInitGuard&) = delete;
    ComInitGuard& operator=(const ComInitGuard&) = delete;

    [[nodiscard]] HRESULT hr() const noexcept { return hr_; }
    [[nodiscard]] bool ok() const noexcept { return SUCCEEDED(hr_) || hr_ == RPC_E_CHANGED_MODE; }

private:
    HRESULT hr_{E_FAIL};
    bool initialized_{false};
};

} // namespace inex
