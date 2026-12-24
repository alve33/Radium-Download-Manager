// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <map>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace radium::ui {

struct LanguageOption {
    std::string locale;
    std::string native_name;
};

using FormatArg = std::pair<std::string_view, std::string_view>;

class LocalizationManager {
public:
    explicit LocalizationManager(std::filesystem::path catalog_root = {});

    bool SetLocale(std::string_view locale);
    std::string GetLocale() const;
    std::string GetRequestedLocale() const;
    uint64_t GetLocaleRevision() const;

    bool HasKey(std::string_view key) const;
    std::string Translate(std::string_view key_or_english) const;
    std::string Format(std::string_view key_or_english,
                       std::initializer_list<FormatArg> args) const;
    std::string Format(std::string_view key_or_english,
                       const std::vector<FormatArg>& args) const;
    std::string Plural(std::string_view key_base,
                       int64_t count,
                       std::initializer_list<FormatArg> extra_args = {}) const;

    bool IsRightToLeft() const;
    void SetPseudoLocale(bool enabled);
    bool IsPseudoLocale() const;

    std::string LastError() const;
    size_t MissingKeyCount() const;

    static const std::vector<LanguageOption>& Languages();
    static std::string ResolveSystemLocale();
    static std::string NormalizeLocale(std::string_view locale);
    static std::string SelectPluralForm(std::string_view locale, int64_t count);

private:
    bool LoadCatalog(std::string_view locale, std::map<std::string, std::string>& out, std::string& error_out) const;
    std::string TranslateUnlocked(std::string_view key_or_english) const;
    static std::string ApplyPseudo(std::string_view text);

    std::filesystem::path m_catalog_root;
    mutable std::mutex m_mutex;
    std::string m_locale{"en"};
    std::string m_requested_locale{"en"};
    uint64_t m_revision{0};
    bool m_pseudo_locale{false};
    std::string m_last_error;
    std::map<std::string, std::string> m_english;
    std::map<std::string, std::string> m_messages;
    mutable std::map<std::string, bool> m_missing_logged;
};

LocalizationManager& GetLocalizationManager();

} // namespace radium::ui
