// SPDX-License-Identifier: Apache-2.0
// Lightweight 128 KiB stack-reserved OS thread wrapper for Windows HTTP segment workers.
#pragma once

#include <functional>
#include <memory>
#include <system_error>
#include <utility>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <thread>
#endif

namespace radium::brisk {

class LightweightThread {
public:
    LightweightThread() = default;

    template <typename Fn, typename... Args>
    explicit LightweightThread(Fn&& fn, Args&&... args) {
        auto task = std::make_unique<std::function<void()>>(
            [f = std::forward<Fn>(fn), ... a = std::forward<Args>(args)]() mutable {
                f(std::move(a)...);
            });
#ifdef _WIN32
        constexpr SIZE_T kStackReserveBytes = 1048576; // 1 MiB stack reservation for WinHTTP/libcurl/OpenSSL
        HANDLE h = CreateThread(
            nullptr,
            kStackReserveBytes,
            &Trampoline,
            task.get(),
            STACK_SIZE_PARAM_IS_A_RESERVATION,
            nullptr);
        if (h) {
            task.release();
            m_handle = h;
        } else {
            throw std::system_error(static_cast<int>(GetLastError()), std::system_category(), "CreateThread failed");
        }
#else
        m_thread = std::thread([t = std::move(task)]() { (*t)(); });
#endif
    }

    ~LightweightThread() {
        if (joinable()) {
            join();
        }
    }

    LightweightThread(const LightweightThread&) = delete;
    LightweightThread& operator=(const LightweightThread&) = delete;

    LightweightThread(LightweightThread&& other) noexcept
#ifdef _WIN32
        : m_handle(std::exchange(other.m_handle, nullptr)) {}
#else
        : m_thread(std::move(other.m_thread)) {}
#endif

    LightweightThread& operator=(LightweightThread&& other) noexcept {
        if (this != &other) {
            if (joinable()) join();
#ifdef _WIN32
            m_handle = std::exchange(other.m_handle, nullptr);
#else
            m_thread = std::move(other.m_thread);
#endif
        }
        return *this;
    }

    bool joinable() const noexcept {
#ifdef _WIN32
        return m_handle != nullptr;
#else
        return m_thread.joinable();
#endif
    }

    void join() {
#ifdef _WIN32
        if (m_handle) {
            WaitForSingleObject(m_handle, INFINITE);
            CloseHandle(m_handle);
            m_handle = nullptr;
        }
#else
        if (m_thread.joinable()) {
            m_thread.join();
        }
#endif
    }

private:
#ifdef _WIN32
    static DWORD WINAPI Trampoline(LPVOID param) {
        std::unique_ptr<std::function<void()>> fn(
            static_cast<std::function<void()>*>(param));
        if (fn && *fn) {
            (*fn)();
        }
        return 0;
    }
    HANDLE m_handle{nullptr};
#else
    std::thread m_thread;
#endif
};

} // namespace radium::brisk
