// SPDX-License-Identifier: GPL-2.0-or-later
// See LICENSE in the repository root for license terms.
#pragma once

#include <windows.h>
#include <cwchar>
#include <initializer_list>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace Lj1005::UiText {
    enum Id : UINT {
#define BENTEVEO_STRING(name, id, en, es, zh) name = id,
#include "ui_common_strings.rc"
#include "ui_prereq_strings.rc"
#include "ui_uninstall_strings.rc"
#include "ui_preferences_strings.rc"
#undef BENTEVEO_STRING
    };

    inline constexpr LANGID ENGLISH = MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US);
    inline constexpr LANGID SPANISH = MAKELANGID(LANG_SPANISH, SUBLANG_SPANISH_MODERN);
    inline constexpr LANGID SIMPLIFIED_CHINESE = MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_SIMPLIFIED);
    inline constexpr UINT STRINGS_PER_BLOCK = 16;

    inline LANGID MatchLanguage(std::wstring_view name) {
        if (name == L"en" || name.starts_with(L"en-"))
            return ENGLISH;
        if (name == L"es" || name.starts_with(L"es-"))
            return SPANISH;
        if (name == L"zh-Hans" || name.starts_with(L"zh-Hans-") || name == L"zh-CN" || name == L"zh-SG")
            return SIMPLIFIED_CHINESE;
        return 0;
    }

    inline LANGID PreferredLanguage() {
        static const auto language = [] {
            ULONG count = 0, length = 0;
            if (!GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, nullptr, &length) || !length)
                return ENGLISH;
            std::wstring names(length, L'\0');
            if (!GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, names.data(), &length))
                return ENGLISH;
            for (const wchar_t* name = names.c_str(); *name; name += std::wcslen(name) + 1) {
                if (const auto match = MatchLanguage(name))
                    return match;
            }
            return ENGLISH;
        }();
        return language;
    }

    inline HMODULE Module() {
        static const wchar_t anchor = 0;
        static const HMODULE module = [] {
            HMODULE result = nullptr;
            GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               &anchor, &result);
            return result;
        }();
        return module;
    }

    // Win32 string resources store counted UTF-16 strings in blocks of 16.
    inline std::wstring_view Lookup(HMODULE module, Id id, LANGID language) {
        const auto resource =
            FindResourceExW(module, RT_STRING, MAKEINTRESOURCEW(id / STRINGS_PER_BLOCK + 1), language);
        if (!resource)
            return {};
        const auto* data = static_cast<const wchar_t*>(LockResource(LoadResource(module, resource)));
        if (!data)
            return {};
        std::span remaining(data, SizeofResource(module, resource) / sizeof(wchar_t));
        for (UINT index = 0; !remaining.empty(); ++index) {
            const auto length = static_cast<std::size_t>(remaining.front());
            remaining = remaining.subspan(1);
            if (length > remaining.size())
                break;
            if (index == id % STRINGS_PER_BLOCK)
                return {remaining.data(), length};
            remaining = remaining.subspan(length);
        }
        return {};
    }

    inline std::wstring Text(Id id, LANGID language = PreferredLanguage(), HMODULE module = Module()) {
        const auto value = Lookup(module, id, language);
        return std::wstring(value.empty() && language != ENGLISH ? Lookup(module, id, ENGLISH) : value);
    }

    inline std::wstring FormatPattern(std::wstring_view pattern, std::initializer_list<std::wstring_view> arguments) {
        std::wstring result;
        for (std::size_t index = 0; index < pattern.size(); ++index) {
            if (index + 2 < pattern.size() && pattern[index] == L'{' && pattern[index + 2] == L'}' &&
                pattern[index + 1] >= L'1' && pattern[index + 1] <= L'9') {
                const auto argument = static_cast<std::size_t>(pattern[index + 1] - L'1');
                if (argument < arguments.size()) {
                    result += arguments.begin()[argument];
                    index += 2;
                    continue;
                }
            }
            result += pattern[index];
        }
        return result;
    }

    inline std::wstring Format(Id id, std::initializer_list<std::wstring_view> arguments) {
        return FormatPattern(Text(id), arguments);
    }

    inline void Set(HWND window, int control, Id id) {
        if (const auto handle = GetDlgItem(window, control))
            SetWindowTextW(handle, Text(id).c_str());
    }

    class Error : public std::exception {
    public:
        explicit Error(Id id) : Error(Text(id)) {}

        explicit Error(std::wstring text) : message(std::move(text)) {}

        const std::wstring message;
    };

    class NativeError : public std::system_error {
    public:
        NativeError(Id action, DWORD code)
            : std::system_error(static_cast<int>(code), std::system_category()), operation(action) {}

        const Id operation;
    };

    inline std::wstring Describe(const std::exception& failure) {
        if (const auto* localized = dynamic_cast<const Error*>(&failure))
            return localized->message;
        if (const auto* system = dynamic_cast<const std::system_error*>(&failure)) {
            const auto* native = dynamic_cast<const NativeError*>(system);
            const auto code = static_cast<DWORD>(system->code().value());
            const auto action = Text(native ? native->operation : OperationFailed);
            wchar_t detail[512]{};
            const DWORD flags = FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS;
            if (!FormatMessageW(flags, nullptr, code, PreferredLanguage(), detail, ARRAYSIZE(detail), nullptr))
                FormatMessageW(flags, nullptr, code, ENGLISH, detail, ARRAYSIZE(detail), nullptr);
            std::wstring_view explanation(detail);
            const auto end = explanation.find_last_not_of(L" \t\r\n");
            explanation = end == std::wstring_view::npos ? std::wstring_view{} : explanation.substr(0, end + 1);
            if (explanation.empty())
                return Format(WindowsErrorCode, {action, std::to_wstring(code)});
            return Format(WindowsErrorDetail, {action, explanation, std::to_wstring(code)});
        }
        return Text(OperationFailed);
    }
}
