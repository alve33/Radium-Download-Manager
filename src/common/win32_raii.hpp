// SPDX-License-Identifier: Apache-2.0
// Radium Common Layer — Lightweight RAII Wrappers for Win32 & GDI Handles
#pragma once

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace radium::win32 {

struct HandleDeleter {
    void operator()(HANDLE h) const noexcept {
        if (h && h != INVALID_HANDLE_VALUE) {
            CloseHandle(h);
        }
    }
};

class UniqueHandle {
public:
    UniqueHandle() noexcept = default;
    explicit UniqueHandle(HANDLE h) noexcept : m_handle(h) {}
    ~UniqueHandle() noexcept { reset(); }

    UniqueHandle(const UniqueHandle&) = delete;
    UniqueHandle& operator=(const UniqueHandle&) = delete;

    UniqueHandle(UniqueHandle&& other) noexcept : m_handle(other.release()) {}
    UniqueHandle& operator=(UniqueHandle&& other) noexcept {
        if (this != &other) {
            reset(other.release());
        }
        return *this;
    }

    HANDLE get() const noexcept { return m_handle; }
    bool valid() const noexcept { return m_handle != nullptr && m_handle != INVALID_HANDLE_VALUE; }
    explicit operator bool() const noexcept { return valid(); }

    HANDLE release() noexcept {
        HANDLE h = m_handle;
        m_handle = nullptr;
        return h;
    }

    void reset(HANDLE h = nullptr) noexcept {
        if (m_handle && m_handle != INVALID_HANDLE_VALUE) {
            CloseHandle(m_handle);
        }
        m_handle = h;
    }

private:
    HANDLE m_handle{nullptr};
};

template <typename GdiT, BOOL(WINAPI* DeleteFn)(HGDIOBJ)>
class UniqueGdiObject {
public:
    UniqueGdiObject() noexcept = default;
    explicit UniqueGdiObject(GdiT obj) noexcept : m_obj(obj) {}
    ~UniqueGdiObject() noexcept { reset(); }

    UniqueGdiObject(const UniqueGdiObject&) = delete;
    UniqueGdiObject& operator=(const UniqueGdiObject&) = delete;

    UniqueGdiObject(UniqueGdiObject&& other) noexcept : m_obj(other.release()) {}
    UniqueGdiObject& operator=(UniqueGdiObject&& other) noexcept {
        if (this != &other) {
            reset(other.release());
        }
        return *this;
    }

    GdiT get() const noexcept { return m_obj; }
    explicit operator bool() const noexcept { return m_obj != nullptr; }

    GdiT release() noexcept {
        GdiT o = m_obj;
        m_obj = nullptr;
        return o;
    }

    void reset(GdiT obj = nullptr) noexcept {
        if (m_obj) {
            DeleteFn(m_obj);
        }
        m_obj = obj;
    }

private:
    GdiT m_obj{nullptr};
};

using UniqueHBrush = UniqueGdiObject<HBRUSH, &DeleteObject>;
using UniqueHPen   = UniqueGdiObject<HPEN, &DeleteObject>;
using UniqueHFont  = UniqueGdiObject<HFONT, &DeleteObject>;
using UniqueHBitmap = UniqueGdiObject<HBITMAP, &DeleteObject>;
using UniqueRegion = UniqueGdiObject<HRGN, &DeleteObject>;

class UniqueHDc {
public:
    UniqueHDc() noexcept = default;
    explicit UniqueHDc(HDC hdc) noexcept : m_hdc(hdc) {}
    ~UniqueHDc() noexcept { reset(); }

    UniqueHDc(const UniqueHDc&) = delete;
    UniqueHDc& operator=(const UniqueHDc&) = delete;

    UniqueHDc(UniqueHDc&& other) noexcept : m_hdc(other.release()) {}
    UniqueHDc& operator=(UniqueHDc&& other) noexcept {
        if (this != &other) {
            reset(other.release());
        }
        return *this;
    }

    HDC get() const noexcept { return m_hdc; }
    explicit operator bool() const noexcept { return m_hdc != nullptr; }

    HDC release() noexcept {
        HDC h = m_hdc;
        m_hdc = nullptr;
        return h;
    }

    void reset(HDC hdc = nullptr) noexcept {
        if (m_hdc) {
            DeleteDC(m_hdc);
        }
        m_hdc = hdc;
    }

private:
    HDC m_hdc{nullptr};
};

class UniqueSelectObject {
public:
    UniqueSelectObject(HDC hdc, HGDIOBJ obj) noexcept
        : m_hdc(hdc), m_prev(hdc && obj ? SelectObject(hdc, obj) : nullptr) {}
    ~UniqueSelectObject() noexcept { reset(); }

    UniqueSelectObject(const UniqueSelectObject&) = delete;
    UniqueSelectObject& operator=(const UniqueSelectObject&) = delete;

    UniqueSelectObject(UniqueSelectObject&& other) noexcept
        : m_hdc(other.m_hdc), m_prev(other.m_prev) {
        other.m_hdc = nullptr;
        other.m_prev = nullptr;
    }
    UniqueSelectObject& operator=(UniqueSelectObject&& other) noexcept {
        if (this != &other) {
            reset();
            m_hdc = other.m_hdc;
            m_prev = other.m_prev;
            other.m_hdc = nullptr;
            other.m_prev = nullptr;
        }
        return *this;
    }

    HGDIOBJ previous() const noexcept { return m_prev; }
    explicit operator bool() const noexcept { return m_prev != nullptr && m_prev != HGDI_ERROR; }

    void reset() noexcept {
        if (m_hdc && m_prev && m_prev != HGDI_ERROR) {
            SelectObject(m_hdc, m_prev);
        }
        m_hdc = nullptr;
        m_prev = nullptr;
    }

private:
    HDC m_hdc{nullptr};
    HGDIOBJ m_prev{nullptr};
};

class UniqueHIcon {
public:
    UniqueHIcon() noexcept = default;
    explicit UniqueHIcon(HICON icon) noexcept : m_icon(icon) {}
    ~UniqueHIcon() noexcept { reset(); }

    UniqueHIcon(const UniqueHIcon&) = delete;
    UniqueHIcon& operator=(const UniqueHIcon&) = delete;

    UniqueHIcon(UniqueHIcon&& other) noexcept : m_icon(other.release()) {}
    UniqueHIcon& operator=(UniqueHIcon&& other) noexcept {
        if (this != &other) {
            reset(other.release());
        }
        return *this;
    }

    HICON get() const noexcept { return m_icon; }
    explicit operator bool() const noexcept { return m_icon != nullptr; }

    HICON release() noexcept {
        HICON i = m_icon;
        m_icon = nullptr;
        return i;
    }

    void reset(HICON icon = nullptr) noexcept {
        if (m_icon) {
            DestroyIcon(m_icon);
        }
        m_icon = icon;
    }

private:
    HICON m_icon{nullptr};
};

} // namespace radium::win32
#endif
