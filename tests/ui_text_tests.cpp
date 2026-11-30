// SPDX-License-Identifier: GPL-2.0-or-later
// See LICENSE in the repository root for license terms.
#include "lj1005/ui_text.hpp"
#include <algorithm>
#include <array>
#include <iostream>

namespace {
    namespace UiText = Lj1005::UiText;

    constexpr std::array LANGUAGES{UiText::ENGLISH, UiText::SPANISH, UiText::SIMPLIFIED_CHINESE};

    struct Entry {
        UiText::Id id;
        std::array<std::wstring_view, LANGUAGES.size()> translations;
    };

#define BENTEVEO_STRING(name, id, en, es, zh) Entry{UiText::name, {en, es, zh}},
    constexpr Entry COMMON[] = {
#include "lj1005/ui_common_strings.rc"
    };
    constexpr Entry PREREQUISITES[] = {
#include "lj1005/ui_prereq_strings.rc"
    };
    constexpr Entry UNINSTALL[] = {
#include "lj1005/ui_uninstall_strings.rc"
    };
    constexpr Entry PREFERENCES[] = {
#include "lj1005/ui_preferences_strings.rc"
    };
#undef BENTEVEO_STRING

    std::array<unsigned, 9> Placeholders(std::wstring_view pattern) {
        std::array<unsigned, 9> counts{};
        for (unsigned index = 0; index < counts.size(); ++index) {
            const auto key = L"{" + std::to_wstring(index + 1) + L"}";
            for (auto cursor = pattern.find(key); cursor != std::wstring_view::npos;
                 cursor = pattern.find(key, cursor + key.size()))
                ++counts[index];
        }
        return counts;
    }

    bool Verify(HMODULE module, std::span<const Entry> entries) {
        for (const auto& entry : entries) {
            const auto expected = Placeholders(entry.translations.front());
            for (std::size_t index = 0; index < LANGUAGES.size(); ++index) {
                const auto loaded = UiText::Lookup(module, entry.id, LANGUAGES[index]);
                if (loaded.empty() || loaded != entry.translations[index] || Placeholders(loaded) != expected) {
                    std::cerr << "Invalid string resource " << entry.id << " for language " << LANGUAGES[index] << '\n';
                    return false;
                }
            }
        }
        return true;
    }
}

int wmain(int argc, wchar_t** argv) {
    const std::array catalogs{std::span<const Entry>(PREREQUISITES), std::span<const Entry>(UNINSTALL),
                              std::span<const Entry>(PREFERENCES)};
    if (argc != static_cast<int>(catalogs.size()) + 1)
        return 1;
    for (std::size_t index = 0; index < catalogs.size(); ++index) {
        const auto module = LoadLibraryExW(argv[index + 1], nullptr, LOAD_LIBRARY_AS_DATAFILE_EXCLUSIVE);
        if (!module) {
            std::wcerr << L"Cannot load resources from " << argv[index + 1] << L'\n';
            return 1;
        }
        const bool valid = Verify(module, COMMON) && Verify(module, catalogs[index]) &&
                           UiText::Text(UiText::OperationFailed, MAKELANGID(LANG_JAPANESE, SUBLANG_DEFAULT), module) ==
                               COMMON[0].translations.front();
        FreeLibrary(module);
        if (!valid)
            return 1;
    }
    if (UiText::MatchLanguage(L"en-GB") != UiText::ENGLISH || UiText::MatchLanguage(L"es-AR") != UiText::SPANISH ||
        UiText::MatchLanguage(L"es-419") != UiText::SPANISH ||
        UiText::MatchLanguage(L"zh-Hans") != UiText::SIMPLIFIED_CHINESE ||
        UiText::MatchLanguage(L"zh-CN") != UiText::SIMPLIFIED_CHINESE ||
        UiText::MatchLanguage(L"zh-SG") != UiText::SIMPLIFIED_CHINESE || UiText::MatchLanguage(L"zh-Hant") ||
        UiText::MatchLanguage(L"zh-TW") || UiText::MatchLanguage(L"ja-JP"))
        return 1;
    if (UiText::FormatPattern(L"{2} {1} {2}", {L"C:\\printer\\{2}", L"USB004"}) != L"USB004 C:\\printer\\{2} USB004")
        return 1;
    return 0;
}
