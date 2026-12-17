// SPDX-License-Identifier: Apache-2.0
#pragma once

#ifdef _WIN32
#include <windows.h>
#include <uiautomation.h>

namespace radium::ui {

class DesktopView;

class RadiumTaskListUiaProvider final : public IRawElementProviderSimple {
public:
    explicit RadiumTaskListUiaProvider(HWND hwnd, DesktopView* view)
        : m_ref(1), m_hwnd(hwnd), m_view(view) {}

    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&m_ref); }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG r = InterlockedDecrement(&m_ref);
        if (r == 0) delete this;
        return r;
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IRawElementProviderSimple)) {
            *ppv = static_cast<IRawElementProviderSimple*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    HRESULT STDMETHODCALLTYPE get_ProviderOptions(ProviderOptions* pRetVal) override {
        if (!pRetVal) return E_POINTER;
        *pRetVal = ProviderOptions_ServerSideProvider;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetPatternProvider(PATTERNID, IUnknown** pRetVal) override {
        if (!pRetVal) return E_POINTER;
        *pRetVal = nullptr;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetPropertyValue(PROPERTYID propertyId, VARIANT* pRetVal) override {
        if (!pRetVal) return E_POINTER;
        VariantInit(pRetVal);
        if (propertyId == UIA_ControlTypePropertyId) {
            pRetVal->vt = VT_I4;
            pRetVal->lVal = UIA_ListControlTypeId;
        } else if (propertyId == UIA_NamePropertyId) {
            pRetVal->vt = VT_BSTR;
            pRetVal->bstrVal = SysAllocString(L"Radium Downloads");
        } else if (propertyId == UIA_IsControlElementPropertyId || propertyId == UIA_IsContentElementPropertyId) {
            pRetVal->vt = VT_BOOL;
            pRetVal->boolVal = VARIANT_TRUE;
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_HostRawElementProvider(IRawElementProviderSimple** pRetVal) override {
        return UiaHostProviderFromHwnd(m_hwnd, pRetVal);
    }

private:
    LONG m_ref;
    HWND m_hwnd;
    DesktopView* m_view;
};

} // namespace radium::ui
#endif
