// SPDX-License-Identifier: Apache-2.0
#pragma once

#ifdef _WIN32
#include <windows.h>
#include <unknwn.h>
#include <ole2.h>
#include <oleauto.h>
#include <uiautomation.h>
#pragma comment(lib, "uiautomationcore.lib")
#include <functional>
#include <string>
#include <vector>

namespace radium::ui {

class DesktopView;
class RadiumTaskListUiaProvider;

struct UiaRowSnapshot {
    std::string task_id;
    std::wstring name;
    std::wstring status;
    RECT bounds{};
    bool selected{false};
};

class RadiumTaskRowUiaProvider final : public IRawElementProviderSimple,
                                        public IRawElementProviderFragment,
                                        public ISelectionItemProvider {
public:
    RadiumTaskRowUiaProvider(
        HWND hwnd,
        IRawElementProviderFragment* parent,
        UiaRowSnapshot row,
        size_t index,
        std::function<std::vector<UiaRowSnapshot>()> get_rows,
        std::function<void(const std::string&)> on_select)
        : m_ref(1),
          m_hwnd(hwnd),
          m_parent(parent),
          m_row(std::move(row)),
          m_index(index),
          m_get_rows(std::move(get_rows)),
          m_on_select(std::move(on_select)) {
        if (m_parent) m_parent->AddRef();
    }

    ~RadiumTaskRowUiaProvider() {
        if (m_parent) m_parent->Release();
    }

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
        if (riid == __uuidof(IRawElementProviderFragment)) {
            *ppv = static_cast<IRawElementProviderFragment*>(this);
            AddRef();
            return S_OK;
        }
        if (riid == __uuidof(ISelectionItemProvider)) {
            *ppv = static_cast<ISelectionItemProvider*>(this);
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
    HRESULT STDMETHODCALLTYPE GetPatternProvider(PATTERNID patternId, IUnknown** pRetVal) override {
        if (!pRetVal) return E_POINTER;
        if (patternId == UIA_SelectionItemPatternId) {
            *pRetVal = static_cast<ISelectionItemProvider*>(this);
            AddRef();
            return S_OK;
        }
        *pRetVal = nullptr;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetPropertyValue(PROPERTYID propertyId, VARIANT* pRetVal) override {
        if (!pRetVal) return E_POINTER;
        VariantInit(pRetVal);
        if (propertyId == UIA_ControlTypePropertyId) {
            pRetVal->vt = VT_I4;
            pRetVal->lVal = UIA_ListItemControlTypeId;
        } else if (propertyId == UIA_NamePropertyId) {
            pRetVal->vt = VT_BSTR;
            pRetVal->bstrVal = SysAllocString(m_row.name.c_str());
        } else if (propertyId == UIA_HelpTextPropertyId) {
            pRetVal->vt = VT_BSTR;
            pRetVal->bstrVal = SysAllocString(m_row.status.c_str());
        } else if (propertyId == UIA_IsControlElementPropertyId ||
                   propertyId == UIA_IsContentElementPropertyId ||
                   propertyId == UIA_IsKeyboardFocusablePropertyId ||
                   propertyId == UIA_IsEnabledPropertyId) {
            pRetVal->vt = VT_BOOL;
            pRetVal->boolVal = VARIANT_TRUE;
        } else if (propertyId == UIA_HasKeyboardFocusPropertyId) {
            pRetVal->vt = VT_BOOL;
            pRetVal->boolVal = m_row.selected ? VARIANT_TRUE : VARIANT_FALSE;
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_HostRawElementProvider(IRawElementProviderSimple** pRetVal) override {
        if (!pRetVal) return E_POINTER;
        *pRetVal = nullptr;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE Navigate(NavigateDirection direction, IRawElementProviderFragment** pRetVal) override {
        if (!pRetVal) return E_POINTER;
        *pRetVal = nullptr;
        if (direction == NavigateDirection_Parent) {
            if (m_parent) {
                *pRetVal = m_parent;
                m_parent->AddRef();
            }
            return S_OK;
        }
        if (direction == NavigateDirection_NextSibling || direction == NavigateDirection_PreviousSibling) {
            if (!m_get_rows) return S_OK;
            auto rows = m_get_rows();
            if (direction == NavigateDirection_NextSibling && m_index + 1 < rows.size()) {
                *pRetVal = new RadiumTaskRowUiaProvider(
                    m_hwnd, m_parent, std::move(rows[m_index + 1]), m_index + 1, m_get_rows, m_on_select);
            } else if (direction == NavigateDirection_PreviousSibling && m_index > 0 && m_index - 1 < rows.size()) {
                *pRetVal = new RadiumTaskRowUiaProvider(
                    m_hwnd, m_parent, std::move(rows[m_index - 1]), m_index - 1, m_get_rows, m_on_select);
            }
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetRuntimeId(SAFEARRAY** pRetVal) override {
        if (!pRetVal) return E_POINTER;
        int runtime_id[3] = {UiaAppendRuntimeId,
                             static_cast<int>(reinterpret_cast<intptr_t>(m_hwnd) & 0x7FFFFFFF),
                             static_cast<int>(m_index + 1)};
        SAFEARRAY* psa = SafeArrayCreateVector(VT_I4, 0, 3);
        if (!psa) return E_OUTOFMEMORY;
        for (LONG i = 0; i < 3; ++i) {
            SafeArrayPutElement(psa, &i, &runtime_id[i]);
        }
        *pRetVal = psa;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_BoundingRectangle(UiaRect* pRetVal) override {
        if (!pRetVal) return E_POINTER;
        POINT pt{m_row.bounds.left, m_row.bounds.top};
        if (m_hwnd && IsWindow(m_hwnd)) {
            ClientToScreen(m_hwnd, &pt);
        }
        pRetVal->left = static_cast<double>(pt.x);
        pRetVal->top = static_cast<double>(pt.y);
        pRetVal->width = static_cast<double>(m_row.bounds.right - m_row.bounds.left);
        pRetVal->height = static_cast<double>(m_row.bounds.bottom - m_row.bounds.top);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetEmbeddedFragmentRoots(SAFEARRAY** pRetVal) override {
        if (!pRetVal) return E_POINTER;
        *pRetVal = nullptr;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetFocus() override {
        if (m_on_select && !m_row.task_id.empty()) {
            m_on_select(m_row.task_id);
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_FragmentRoot(IRawElementProviderFragmentRoot** pRetVal) override {
        if (!pRetVal) return E_POINTER;
        *pRetVal = nullptr;
        if (m_parent) {
            return m_parent->QueryInterface(__uuidof(IRawElementProviderFragmentRoot), reinterpret_cast<void**>(pRetVal));
        }
        return S_OK;
    }

    // ISelectionItemProvider
    HRESULT STDMETHODCALLTYPE Select() override { return SetFocus(); }
    HRESULT STDMETHODCALLTYPE AddToSelection() override { return SetFocus(); }
    HRESULT STDMETHODCALLTYPE RemoveFromSelection() override { return S_OK; }
    HRESULT STDMETHODCALLTYPE get_IsSelected(BOOL* pRetVal) override {
        if (!pRetVal) return E_POINTER;
        *pRetVal = m_row.selected ? TRUE : FALSE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_SelectionContainer(IRawElementProviderSimple** pRetVal) override {
        if (!pRetVal) return E_POINTER;
        *pRetVal = nullptr;
        if (m_parent) {
            return m_parent->QueryInterface(__uuidof(IRawElementProviderSimple), reinterpret_cast<void**>(pRetVal));
        }
        return S_OK;
    }

private:
    LONG m_ref;
    HWND m_hwnd;
    IRawElementProviderFragment* m_parent;
    UiaRowSnapshot m_row;
    size_t m_index;
    std::function<std::vector<UiaRowSnapshot>()> m_get_rows;
    std::function<void(const std::string&)> m_on_select;
};

class RadiumTaskListUiaProvider final : public IRawElementProviderSimple,
                                        public IRawElementProviderFragment,
                                        public IRawElementProviderFragmentRoot,
                                        public ISelectionProvider {
public:
    explicit RadiumTaskListUiaProvider(HWND hwnd, DesktopView* view)
        : m_ref(1), m_hwnd(hwnd), m_view(view) {}

    void SetCallbacks(
        std::function<std::vector<UiaRowSnapshot>()> get_rows,
        std::function<void(const std::string&)> on_select) {
        m_get_rows = std::move(get_rows);
        m_on_select = std::move(on_select);
    }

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
        if (riid == __uuidof(IRawElementProviderFragment)) {
            *ppv = static_cast<IRawElementProviderFragment*>(this);
            AddRef();
            return S_OK;
        }
        if (riid == __uuidof(IRawElementProviderFragmentRoot)) {
            *ppv = static_cast<IRawElementProviderFragmentRoot*>(this);
            AddRef();
            return S_OK;
        }
        if (riid == __uuidof(ISelectionProvider)) {
            *ppv = static_cast<ISelectionProvider*>(this);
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
    HRESULT STDMETHODCALLTYPE GetPatternProvider(PATTERNID patternId, IUnknown** pRetVal) override {
        if (!pRetVal) return E_POINTER;
        if (patternId == UIA_SelectionPatternId) {
            *pRetVal = static_cast<ISelectionProvider*>(this);
            AddRef();
            return S_OK;
        }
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
        } else if (propertyId == UIA_AutomationIdPropertyId) {
            pRetVal->vt = VT_BSTR;
            pRetVal->bstrVal = SysAllocString(L"RadiumTaskList");
        } else if (propertyId == UIA_ClassNamePropertyId) {
            pRetVal->vt = VT_BSTR;
            pRetVal->bstrVal = SysAllocString(L"RadiumTaskList");
        } else if (propertyId == UIA_LocalizedControlTypePropertyId) {
            pRetVal->vt = VT_BSTR;
            pRetVal->bstrVal = SysAllocString(L"download list");
        } else if (propertyId == UIA_IsControlElementPropertyId ||
                   propertyId == UIA_IsContentElementPropertyId ||
                   propertyId == UIA_IsKeyboardFocusablePropertyId ||
                   propertyId == UIA_IsEnabledPropertyId) {
            pRetVal->vt = VT_BOOL;
            pRetVal->boolVal = VARIANT_TRUE;
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_HostRawElementProvider(IRawElementProviderSimple** pRetVal) override {
        return UiaHostProviderFromHwnd(m_hwnd, pRetVal);
    }

    // IRawElementProviderFragment
    HRESULT STDMETHODCALLTYPE Navigate(NavigateDirection direction, IRawElementProviderFragment** pRetVal) override {
        if (!pRetVal) return E_POINTER;
        *pRetVal = nullptr;
        if (!m_get_rows) return S_OK;
        if (direction == NavigateDirection_FirstChild || direction == NavigateDirection_LastChild) {
            auto rows = m_get_rows();
            if (!rows.empty()) {
                const size_t idx = (direction == NavigateDirection_FirstChild) ? 0 : (rows.size() - 1);
                *pRetVal = new RadiumTaskRowUiaProvider(
                    m_hwnd, this, std::move(rows[idx]), idx, m_get_rows, m_on_select);
            }
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetRuntimeId(SAFEARRAY** pRetVal) override {
        if (!pRetVal) return E_POINTER;
        int runtime_id[2] = {UiaAppendRuntimeId, static_cast<int>(reinterpret_cast<intptr_t>(m_hwnd) & 0x7FFFFFFF)};
        SAFEARRAY* psa = SafeArrayCreateVector(VT_I4, 0, 2);
        if (!psa) return E_OUTOFMEMORY;
        for (LONG i = 0; i < 2; ++i) {
            SafeArrayPutElement(psa, &i, &runtime_id[i]);
        }
        *pRetVal = psa;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_BoundingRectangle(UiaRect* pRetVal) override {
        if (!pRetVal) return E_POINTER;
        RECT rc{};
        if (m_hwnd && GetWindowRect(m_hwnd, &rc)) {
            pRetVal->left = static_cast<double>(rc.left);
            pRetVal->top = static_cast<double>(rc.top);
            pRetVal->width = static_cast<double>(rc.right - rc.left);
            pRetVal->height = static_cast<double>(rc.bottom - rc.top);
        } else {
            *pRetVal = UiaRect{0, 0, 0, 0};
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetEmbeddedFragmentRoots(SAFEARRAY** pRetVal) override {
        if (!pRetVal) return E_POINTER;
        *pRetVal = nullptr;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetFocus() override {
        if (m_hwnd && IsWindow(m_hwnd)) {
            ::SetFocus(m_hwnd);
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_FragmentRoot(IRawElementProviderFragmentRoot** pRetVal) override {
        if (!pRetVal) return E_POINTER;
        *pRetVal = static_cast<IRawElementProviderFragmentRoot*>(this);
        AddRef();
        return S_OK;
    }

    // IRawElementProviderFragmentRoot
    HRESULT STDMETHODCALLTYPE ElementProviderFromPoint(double x, double y, IRawElementProviderFragment** pRetVal) override {
        if (!pRetVal) return E_POINTER;
        *pRetVal = nullptr;
        if (!m_get_rows || !m_hwnd || !IsWindow(m_hwnd)) return S_OK;
        POINT pt{static_cast<LONG>(x), static_cast<LONG>(y)};
        ScreenToClient(m_hwnd, &pt);
        auto rows = m_get_rows();
        for (size_t i = 0; i < rows.size(); ++i) {
            if (PtInRect(&rows[i].bounds, pt)) {
                *pRetVal = new RadiumTaskRowUiaProvider(
                    m_hwnd, this, std::move(rows[i]), i, m_get_rows, m_on_select);
                return S_OK;
            }
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetFocus(IRawElementProviderFragment** pRetVal) override {
        if (!pRetVal) return E_POINTER;
        *pRetVal = nullptr;
        if (!m_get_rows) return S_OK;
        auto rows = m_get_rows();
        for (size_t i = 0; i < rows.size(); ++i) {
            if (rows[i].selected) {
                *pRetVal = new RadiumTaskRowUiaProvider(
                    m_hwnd, this, std::move(rows[i]), i, m_get_rows, m_on_select);
                return S_OK;
            }
        }
        return S_OK;
    }

    // ISelectionProvider
    HRESULT STDMETHODCALLTYPE GetSelection(SAFEARRAY** pRetVal) override {
        if (!pRetVal) return E_POINTER;
        *pRetVal = nullptr;
        std::vector<IRawElementProviderSimple*> selected;
        if (m_get_rows) {
            auto rows = m_get_rows();
            for (size_t i = 0; i < rows.size(); ++i) {
                if (rows[i].selected) {
                    auto* row_prov = new RadiumTaskRowUiaProvider(
                        m_hwnd, this, std::move(rows[i]), i, m_get_rows, m_on_select);
                    selected.push_back(static_cast<IRawElementProviderSimple*>(row_prov));
                }
            }
        }
        SAFEARRAY* sa = SafeArrayCreateVector(VT_UNKNOWN, 0, static_cast<ULONG>(selected.size()));
        if (!sa) {
            for (auto* p : selected) p->Release();
            return E_OUTOFMEMORY;
        }
        for (LONG i = 0; i < static_cast<LONG>(selected.size()); ++i) {
            SafeArrayPutElement(sa, &i, selected[static_cast<size_t>(i)]);
            selected[static_cast<size_t>(i)]->Release();
        }
        *pRetVal = sa;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_CanSelectMultiple(BOOL* pRetVal) override {
        if (!pRetVal) return E_POINTER;
        *pRetVal = FALSE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_IsSelectionRequired(BOOL* pRetVal) override {
        if (!pRetVal) return E_POINTER;
        *pRetVal = FALSE;
        return S_OK;
    }

private:
    LONG m_ref;
    HWND m_hwnd;
    DesktopView* m_view;
    std::function<std::vector<UiaRowSnapshot>()> m_get_rows;
    std::function<void(const std::string&)> m_on_select;
};

} // namespace radium::ui
#endif
