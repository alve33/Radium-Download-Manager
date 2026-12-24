// SPDX-License-Identifier: Apache-2.0
#include "ui/localization.hpp"

#include "common/json_mini.hpp"
#include "common/path_sanitizer.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <sstream>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace radium::ui {
namespace {

std::filesystem::path DefaultCatalogRoot() {
    return radium::PathSanitizer::GetExecutableDir() / "translations";
}

const std::vector<LanguageOption> kLanguages{
    {"en", "English"}, {"ja", "日本語"}, {"zh-CN", "简体中文"}, {"zh-TW", "繁體中文"},
    {"ko", "한국어"}, {"es", "Español"}, {"fr", "Français"}, {"vi", "Tiếng Việt"},
    {"pt-BR", "Português (Brasil)"}, {"de-DE", "Deutsch"}, {"ru-RU", "Русский"},
    {"it-IT", "Italiano"}, {"nl-NL", "Nederlands"}, {"pl-PL", "Polski"},
    {"tr-TR", "Türkçe"}, {"id-ID", "Bahasa Indonesia"}, {"ar-SA", "العربية"},
    {"fa-IR", "فارسی"}, {"uk-UA", "Українська"}, {"cs-CZ", "Čeština"},
    {"ro-RO", "Română"}, {"th-TH", "ไทย"}, {"sv-SE", "Svenska"}, {"el-GR", "Ελληνικά"}
};

std::string Lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return value;
}

std::string ReplacePlaceholders(std::string text,
                                const std::vector<FormatArg>& args) {
    for (const auto& [name, val] : args) {
        std::string token;
        token.reserve(name.size() + 2);
        token.push_back('{');
        token.append(name.data(), name.size());
        token.push_back('}');
        size_t pos = 0;
        while ((pos = text.find(token, pos)) != std::string::npos) {
            text.replace(pos, token.size(), val.data(), val.size());
            pos += val.size();
        }
    }
    return text;
}

} // namespace

LocalizationManager::LocalizationManager(std::filesystem::path catalog_root)
    : m_catalog_root(catalog_root.empty() ? DefaultCatalogRoot() : std::move(catalog_root)) {
    SetLocale("en");
}

const std::vector<LanguageOption>& LocalizationManager::Languages() {
    return kLanguages;
}

std::string LocalizationManager::NormalizeLocale(std::string_view requested) {
    if (requested == "system") return ResolveSystemLocale();
    const std::string normalized = Lower(std::string(requested));
    for (const auto& language : kLanguages) {
        if (Lower(language.locale) == normalized) return language.locale;
    }
    const auto dash = normalized.find('-');
    const std::string base = normalized.substr(0, dash);
    if (base == "zh") {
        return (normalized.find("tw") != std::string::npos ||
                normalized.find("hk") != std::string::npos ||
                normalized.find("hant") != std::string::npos)
                   ? "zh-TW"
                   : "zh-CN";
    }
    if (base == "pt") return "pt-BR";
    for (const auto& language : kLanguages) {
        const std::string lang_lower = Lower(language.locale);
        if (lang_lower.substr(0, lang_lower.find('-')) == base) return language.locale;
    }
    return {};
}

std::string LocalizationManager::ResolveSystemLocale() {
#ifdef _WIN32
    wchar_t locale_name[LOCALE_NAME_MAX_LENGTH]{};
    if (GetUserDefaultLocaleName(locale_name, LOCALE_NAME_MAX_LENGTH) > 0) {
        int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, locale_name, -1, nullptr, 0, nullptr, nullptr);
        if (size > 1) {
            std::string locale(static_cast<size_t>(size), '\0');
            WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, locale_name, -1, locale.data(), size, nullptr, nullptr);
            locale.resize(static_cast<size_t>(size - 1));
            const std::string resolved = NormalizeLocale(locale);
            return resolved.empty() ? "en" : resolved;
        }
    }
#else
    if (const char* env_locale = std::getenv("LC_ALL"); env_locale && *env_locale) {
        const std::string resolved = NormalizeLocale(env_locale);
        if (!resolved.empty()) return resolved;
    }
    if (const char* env_locale = std::getenv("LANG"); env_locale && *env_locale) {
        const std::string resolved = NormalizeLocale(env_locale);
        if (!resolved.empty()) return resolved;
    }
#endif
    return "en";
}

std::string LocalizationManager::SelectPluralForm(std::string_view locale, int64_t count) {
    const int64_t n = count < 0 ? -count : count;
    const std::string lower = Lower(std::string(locale));
    const std::string base = lower.substr(0, lower.find('-'));

    if (base == "ar") {
        if (n == 0) return "zero";
        if (n == 1) return "one";
        if (n == 2) return "two";
        const int64_t mod100 = n % 100;
        if (mod100 >= 3 && mod100 <= 10) return "few";
        if (mod100 >= 11 && mod100 <= 99) return "many";
        return "other";
    }
    if (base == "ru" || base == "uk" || base == "pl") {
        const int64_t mod10 = n % 10;
        const int64_t mod100 = n % 100;
        if (mod10 == 1 && mod100 != 11) return "one";
        if (mod10 >= 2 && mod10 <= 4 && (mod100 < 12 || mod100 > 14)) return "few";
        return "many";
    }
    if (base == "cs") {
        if (n == 1) return "one";
        if (n >= 2 && n <= 4) return "few";
        return "other";
    }
    if (base == "ja" || base == "zh" || base == "ko" || base == "vi" || base == "th" || base == "id") {
        return "other";
    }
    return n == 1 ? "one" : "other";
}

std::string LocalizationManager::ApplyPseudo(std::string_view text) {
    std::string out;
    out.reserve(text.size() + 8);
    out.append("[");
    bool in_placeholder = false;
    for (unsigned char c : text) {
        if (c == '{') {
            in_placeholder = true;
            out.push_back('{');
            continue;
        }
        if (c == '}') {
            in_placeholder = false;
            out.push_back('}');
            continue;
        }
        if (in_placeholder) {
            out.push_back(static_cast<char>(c));
            continue;
        }
        switch (c) {
            case 'a': out.append("\xC3\xA1"); break;
            case 'e': out.append("\xC3\xA9"); break;
            case 'i': out.append("\xC3\xAD"); break;
            case 'o': out.append("\xC3\xB3"); break;
            case 'u': out.append("\xC3\xBA"); break;
            case 'A': out.append("\xC3\x81"); break;
            case 'E': out.append("\xC3\x89"); break;
            case 'I': out.append("\xC3\x8D"); break;
            case 'O': out.append("\xC3\x93"); break;
            case 'U': out.append("\xC3\x9A"); break;
            default: out.push_back(static_cast<char>(c)); break;
        }
    }
    out.append("]");
    return out;
}

bool LocalizationManager::LoadCatalog(std::string_view locale,
                                      std::map<std::string, std::string>& out,
                                      std::string& error_out) const {
    const auto catalog_path = m_catalog_root / "desktop.json";
    std::ifstream file(catalog_path, std::ios::binary);
    if (!file) {
        error_out = "catalog_missing:" + catalog_path.string();
        return false;
    }
    const std::string contents((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    try {
        const auto root = radium::json::Parse(contents);
        if (!root.is_object()) {
            error_out = "catalog_malformed:root_not_object";
            return false;
        }
        const auto& locales_obj = root["locales"];
        if (!locales_obj.is_object()) {
            error_out = "catalog_malformed:missing_locales_object";
            return false;
        }
        const std::string loc_key(locale);
        const auto& messages = locales_obj[loc_key];
        if (!messages.is_object()) {
            error_out = "locale_not_found:" + loc_key;
            return false;
        }
        for (const auto& [key, value] : messages.as_object()) {
            if (value.is_string()) out.emplace(key, value.as_string());
        }
        return true;
    } catch (const std::exception& ex) {
        error_out = std::string("catalog_parse_error:") + ex.what();
        return false;
    }
}

bool LocalizationManager::SetLocale(std::string_view requested) {
    const std::string req_str(requested);
    if (req_str == "qps-ploc") {
        std::map<std::string, std::string> english;
        std::string en_err;
        const bool en_ok = LoadCatalog("en", english, en_err);
        std::lock_guard lock(m_mutex);
        m_requested_locale = req_str;
        m_locale = "en";
        m_pseudo_locale = true;
        m_english = english;
        m_messages = std::move(english);
        m_last_error = en_ok ? "" : en_err;
        ++m_revision;
        return en_ok;
    }

    std::string normalized = NormalizeLocale(requested);
    const bool supported = requested == "system" || !normalized.empty();
    if (normalized.empty()) normalized = "en";

    std::map<std::string, std::string> english;
    std::string en_err;
    const bool en_ok = LoadCatalog("en", english, en_err);

    std::map<std::string, std::string> selected;
    std::string sel_err;
    bool loaded = false;
    if (normalized == "en") {
        selected = english;
        loaded = en_ok;
        sel_err = en_err;
    } else {
        loaded = LoadCatalog(normalized, selected, sel_err);
        if (loaded) {
            for (const auto& [key, value] : english) selected.try_emplace(key, value);
        } else {
            selected = english;
        }
    }

    std::lock_guard lock(m_mutex);
    m_requested_locale = supported ? req_str : "en";
    m_locale = loaded ? std::move(normalized) : "en";
    m_pseudo_locale = false;
    m_english = std::move(english);
    m_messages = std::move(selected);
    m_last_error = loaded ? "" : (sel_err.empty() ? en_err : sel_err);
    ++m_revision;
    return supported && loaded;
}

std::string LocalizationManager::GetLocale() const {
    std::lock_guard lock(m_mutex);
    return m_locale;
}

std::string LocalizationManager::GetRequestedLocale() const {
    std::lock_guard lock(m_mutex);
    return m_requested_locale;
}

uint64_t LocalizationManager::GetLocaleRevision() const {
    std::lock_guard lock(m_mutex);
    return m_revision;
}

bool LocalizationManager::HasKey(std::string_view key) const {
    std::lock_guard lock(m_mutex);
    const std::string k(key);
    return m_messages.find(k) != m_messages.end();
}

std::string LocalizationManager::TranslateUnlocked(std::string_view key_or_english) const {
    const std::string k(key_or_english);
    const auto found = m_messages.find(k);
    if (found != m_messages.end()) {
        return m_pseudo_locale ? ApplyPseudo(found->second) : found->second;
    }
    const auto en_found = m_english.find(k);
    if (en_found != m_english.end()) {
        return m_pseudo_locale ? ApplyPseudo(en_found->second) : en_found->second;
    }
    if (m_missing_logged.size() < 256) {
        m_missing_logged.emplace(k, true);
    }
    return m_pseudo_locale ? ApplyPseudo(k) : k;
}

std::string LocalizationManager::Translate(std::string_view key_or_english) const {
    std::lock_guard lock(m_mutex);
    return TranslateUnlocked(key_or_english);
}

std::string LocalizationManager::Format(std::string_view key_or_english,
                                        std::initializer_list<FormatArg> args) const {
    std::vector<FormatArg> vec(args.begin(), args.end());
    return Format(key_or_english, vec);
}

std::string LocalizationManager::Format(std::string_view key_or_english,
                                        const std::vector<FormatArg>& args) const {
    std::string tmpl;
    {
        std::lock_guard lock(m_mutex);
        tmpl = TranslateUnlocked(key_or_english);
    }
    return ReplacePlaceholders(std::move(tmpl), args);
}

std::string LocalizationManager::Plural(std::string_view key_base,
                                        int64_t count,
                                        std::initializer_list<FormatArg> extra_args) const {
    const std::string count_str = std::to_string(count);
    std::vector<FormatArg> args;
    args.reserve(extra_args.size() + 1);
    args.emplace_back("count", count_str);
    for (const auto& kv : extra_args) args.push_back(kv);

    std::string tmpl;
    {
        std::lock_guard lock(m_mutex);
        const std::string form = SelectPluralForm(m_locale, count);
        const std::string full_key = std::string(key_base) + "." + form;
        const std::string other_key = std::string(key_base) + ".other";
        if (m_messages.find(full_key) != m_messages.end()) {
            tmpl = TranslateUnlocked(full_key);
        } else if (m_messages.find(other_key) != m_messages.end()) {
            tmpl = TranslateUnlocked(other_key);
        } else {
            tmpl = TranslateUnlocked(key_base);
        }
    }
    return ReplacePlaceholders(std::move(tmpl), args);
}

bool LocalizationManager::IsRightToLeft() const {
    std::lock_guard lock(m_mutex);
    return m_locale == "ar-SA" || m_locale == "fa-IR";
}

void LocalizationManager::SetPseudoLocale(bool enabled) {
    std::lock_guard lock(m_mutex);
    if (m_pseudo_locale != enabled) {
        m_pseudo_locale = enabled;
        ++m_revision;
    }
}

bool LocalizationManager::IsPseudoLocale() const {
    std::lock_guard lock(m_mutex);
    return m_pseudo_locale;
}

std::string LocalizationManager::LastError() const {
    std::lock_guard lock(m_mutex);
    return m_last_error;
}

size_t LocalizationManager::MissingKeyCount() const {
    std::lock_guard lock(m_mutex);
    return m_missing_logged.size();
}

LocalizationManager& GetLocalizationManager() {
    static LocalizationManager manager;
    return manager;
}

} // namespace radium::ui
