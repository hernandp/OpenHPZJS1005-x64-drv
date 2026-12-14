// SPDX-License-Identifier: GPL-2.0-or-later
// See LICENSE in the repository root for license terms.
#include "uninstall.hpp"
#include "package_trust.hpp"
#include "uninstall_wizard.h"
#include "wizard_style.hpp"
#include <commctrl.h>
#include <array>
#include <optional>
#include <stdexcept>
#include <system_error>
#include <thread>

namespace Lj1005::Uninstall {
    namespace {
        namespace Fs = std::filesystem;

        constexpr UINT WORK_COMPLETE = WM_APP + 1;
        constexpr UINT WORK_PROGRESS = WM_APP + 2;
        constexpr DWORD PATH_CAPACITY = 32768;
        constexpr int REVIEW_GAP_DLU = 6;
        constexpr int REVIEW_ACTION_GAP_DLU = 8;

        void LayoutWelcome(HWND page) {
            auto top = WizardStyle::HeadingBottom(page, IDC_HEADING) +
                       WizardStyle::VerticalPixels(page, WizardStyle::HEADING_GAP_DLU);
            const auto gap = WizardStyle::VerticalPixels(page, WizardStyle::WELCOME_PARAGRAPH_GAP_DLU);
            for (const auto id : {IDC_WELCOME_MATCHING, IDC_WELCOME_CLOSE, IDC_WELCOME_RECORD})
                top = WizardStyle::FitText(page, id, top) + gap;
        }

        void LayoutReview(HWND page) {
            const auto gap = WizardStyle::VerticalPixels(page, REVIEW_GAP_DLU);
            const auto statusTop = WizardStyle::HeadingBottom(page, IDC_HEADING) + gap;
            const auto detailsTop = WizardStyle::FitText(page, IDC_STATUS, statusTop) + gap;
            const auto details = GetDlgItem(page, IDC_DETAILS);
            const auto bounds = WizardStyle::ControlBounds(page, details);
            const auto action = WizardStyle::ControlBounds(page, GetDlgItem(page, IDC_CHECK));
            const auto detailsBottom = action.top - WizardStyle::VerticalPixels(page, REVIEW_ACTION_GAP_DLU);
            SetWindowPos(details, nullptr, bounds.left, detailsTop, bounds.right - bounds.left,
                         detailsBottom - detailsTop, SWP_NOZORDER | SWP_NOACTIVATE);
        }

        void SetStatus(HWND page, UiText::Id status) {
            UiText::Set(page, IDC_STATUS, status);
            LayoutReview(page);
        }

        enum class Work {
            inspect,
            remove,
            trust
        };

        Fs::path ProgramFolder() {
            std::wstring buffer(PATH_CAPACITY, L'\0');
            const auto length = GetModuleFileNameW(nullptr, buffer.data(), PATH_CAPACITY);
            if (!length || length >= PATH_CAPACITY)
                throw UiText::Error(UiText::MissingDriverFolder);
            buffer.resize(length);
            return Fs::path(buffer).parent_path();
        }

        std::wstring Describe(const State& state) {
            auto text = UiText::Format(UiText::ReferenceVersion, {state.version});
            for (const auto& queue : state.queues) {
                text += L"\r\n" + UiText::Format(UiText::QueueDetails, {queue.name, queue.port});
                if (queue.jobs)
                    text += UiText::Format(UiText::QueuePending, {std::to_wstring(queue.jobs)});
            }
            if (state.driver)
                text +=
                    L"\r\n" + UiText::Format(UiText::PrinterDriver, {L"HP Laserjet 1005 (Project Benteveo Driver)"});
            if (!state.publishedInf.empty())
                text += L"\r\n" + UiText::Format(UiText::DriverStorePackage, {state.publishedInf});
            if (state.monitor)
                text += L"\r\n" + UiText::Text(UiText::MonitorRegistered);
            for (const auto& file : state.files)
                text += L"\r\n" + file.native();
            if (!state.HasDriverComponents())
                text += L"\r\n" + UiText::Text(UiText::ComponentsAbsent);
            if constexpr (PackageTrust::TESTER_PACKAGE)
                text += L"\r\n\r\n" +
                        UiText::Text(state.testerTrust ? UiText::UninstallTrustPresent : UiText::UninstallTrustAbsent);
            return text;
        }

        struct Result {
            std::optional<State> state;
            std::wstring error;
            bool restart = false;
        };

        struct Wizard {
            const Fs::path package = ProgramFolder();
            WizardStyle::Artwork artwork;
            std::optional<State> state;
            std::thread worker;
            Result result;
            Work action = Work::inspect;
            bool started = false;
            bool completed = false;

            explicit Wizard(HINSTANCE instance) : artwork(instance, IDR_WIZARD_ART) {}

            ~Wizard() {
                if (worker.joinable())
                    worker.join();
            }

            void Start(HWND page, Work operation) {
                if (worker.joinable())
                    return;
                action = operation;
                started = true;
                if (operation != Work::trust)
                    completed = false;
                SetStatus(page,
                          operation == Work::trust ? UiText::CertificateDependencies : UiText::CheckingComponents);
                PropSheet_SetWizButtons(GetParent(page), PSWIZB_DISABLEDFINISH);
                EnableWindow(GetDlgItem(GetParent(page), IDCANCEL), FALSE);
                for (const int id : {IDC_CHECK, IDC_CERTIFICATE})
                    EnableWindow(GetDlgItem(page, id), FALSE);
                worker = std::thread([this, page, operation] {
                    Result outcome;
                    try {
                        if (operation == Work::inspect)
                            outcome.state = Inspect(package);
                        else if (operation == Work::remove)
                            outcome.state = Remove(package, state.value(), [page](UiText::Id step) {
                                PostMessageW(page, WORK_PROGRESS, step, 0);
                            });
                        else
                            outcome.state = RemoveTrust(package);
                    }
                    catch (const std::system_error& error) {
                        const auto code = error.code().value();
                        outcome.restart =
                            operation == Work::remove &&
                            (code == ERROR_PRINT_MONITOR_IN_USE || code == ERROR_PRINTER_DRIVER_IN_USE ||
                             code == ERROR_PRINTER_DRIVER_PACKAGE_IN_USE || code == ERROR_SHARING_VIOLATION ||
                             code == ERROR_BUSY || code == ERROR_SUCCESS_REBOOT_REQUIRED ||
                             code == ERROR_SUCCESS_RESTART_REQUIRED);
                        outcome.error = UiText::Describe(error);
                    }
                    catch (const std::exception& error) {
                        outcome.error = UiText::Describe(error);
                    }
                    if (!outcome.error.empty() && operation != Work::inspect) {
                        try {
                            outcome.state = Inspect(package);
                        }
                        catch (const std::exception& error) {
                            outcome.error +=
                                L"\r\n" + UiText::Format(UiText::VerifyRemaining, {UiText::Describe(error)});
                        }
                    }
                    result = std::move(outcome);
                    PostMessageW(page, WORK_COMPLETE, 0, 0);
                });
            }

            void Update(HWND page) const {
                const HWND sheet = GetParent(page);
                const bool canRemove =
                    state && state->HasDriverComponents() && !state->HasPendingJobs() && result.error.empty();
                PropSheet_SetFinishText(sheet, UiText::Text(canRemove ? UiText::Remove : UiText::Exit).c_str());
                PropSheet_SetWizButtons(sheet, PSWIZB_BACK | PSWIZB_FINISH);
                EnableWindow(GetDlgItem(sheet, IDCANCEL), TRUE);
                const bool certificate = completed && state && state->testerTrust;
                ShowWindow(GetDlgItem(page, IDC_CERTIFICATE), certificate ? SW_SHOW : SW_HIDE);
                ShowWindow(GetDlgItem(page, IDC_CHECK), completed ? SW_HIDE : SW_SHOW);
                for (const int id : {IDC_CHECK, IDC_CERTIFICATE})
                    EnableWindow(GetDlgItem(page, id), TRUE);
                UiText::Set(page, IDC_HEADING, completed ? UiText::RemovalComplete : UiText::ReviewRemoval);

                auto status = UiText::CheckingPackage;
                if (result.restart)
                    status = UiText::RestartCleanup;
                else if (!result.error.empty())
                    status = action == Work::trust ? UiText::CertificateAttention : UiText::RemovalAttention;
                else if (completed)
                    status = UiText::CleanupPassed;
                else if (state && state->HasPendingJobs())
                    status = UiText::FinishQueuedJobs;
                else if (canRemove)
                    status = UiText::ClickRemove;
                SetStatus(page, status);

                auto details = UiText::Format(UiText::PackagePath, {package.native()}) + L"\r\n";
                if (!result.error.empty())
                    details += L"\r\n" + result.error + L"\r\n";
                if (state)
                    details += L"\r\n" + Describe(*state);
                SetDlgItemTextW(page, IDC_DETAILS, details.c_str());
            }
        };

        INT_PTR CALLBACK Page(HWND page, UINT message, WPARAM parameter, LPARAM data) {
            if (message == WM_INITDIALOG) {
                const auto* info = reinterpret_cast<const PROPSHEETPAGEW*>(data);
                SetWindowLongPtrW(page, DWLP_USER, info->lParam);
                if (!GetDlgItem(page, IDC_DETAILS)) {
                    UiText::Set(page, IDC_HEADING, UiText::UninstallWelcome);
                    UiText::Set(page, IDC_WELCOME_MATCHING, UiText::UninstallMatching);
                    UiText::Set(page, IDC_WELCOME_CLOSE, UiText::ClosePrinting);
                    UiText::Set(page, IDC_WELCOME_RECORD, UiText::RecordSettings);
                }
                UiText::Set(page, IDC_CHECK, UiText::CheckAgain);
                UiText::Set(page, IDC_CERTIFICATE, UiText::RemoveCertificate);
                WizardStyle::StyleHeading(page, IDC_HEADING);
                if (!GetDlgItem(page, IDC_DETAILS))
                    LayoutWelcome(page);
                ShowWindow(GetDlgItem(page, IDC_CERTIFICATE), SW_HIDE);
                return TRUE;
            }
            auto* wizard = reinterpret_cast<Wizard*>(GetWindowLongPtrW(page, DWLP_USER));
            if (!wizard)
                return FALSE;
            switch (message) {
            case WM_NOTIFY: {
                const auto* notification = reinterpret_cast<const NMHDR*>(data);
                if (notification->code == PSN_SETACTIVE) {
                    if (!GetDlgItem(page, IDC_DETAILS))
                        PropSheet_SetWizButtons(GetParent(page), PSWIZB_NEXT);
                    else if (!wizard->started)
                        wizard->Start(page, Work::inspect);
                    else if (!wizard->worker.joinable())
                        wizard->Update(page);
                    return TRUE;
                }
                if (notification->code == PSN_WIZFINISH) {
                    if (wizard->worker.joinable()) {
                        SetWindowLongPtrW(page, DWLP_MSGRESULT, TRUE);
                        return TRUE;
                    }
                    if (wizard->state && wizard->state->HasDriverComponents() && !wizard->state->HasPendingJobs() &&
                        wizard->result.error.empty()) {
                        wizard->Start(page, Work::remove);
                        SetWindowLongPtrW(page, DWLP_MSGRESULT, TRUE);
                        return TRUE;
                    }
                }
                if (notification->code == PSN_QUERYCANCEL && wizard->worker.joinable()) {
                    SetWindowLongPtrW(page, DWLP_MSGRESULT, TRUE);
                    return TRUE;
                }
                return FALSE;
            }
            case WM_COMMAND:
                if (wizard->worker.joinable())
                    return FALSE;
                switch (LOWORD(parameter)) {
                case IDC_CHECK:
                    wizard->Start(page, Work::inspect);
                    return TRUE;
                case IDC_CERTIFICATE:
                    if (MessageBoxW(page, UiText::Text(UiText::RemoveCertificateConsent).c_str(),
                                    UiText::Text(UiText::UninstallTitle).c_str(),
                                    MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES)
                        wizard->Start(page, Work::trust);
                    return TRUE;
                default:
                    return FALSE;
                }
            case WORK_PROGRESS:
                SetStatus(page, static_cast<UiText::Id>(parameter));
                return TRUE;
            case WM_DPICHANGED_AFTERPARENT:
                if (GetDlgItem(page, IDC_DETAILS))
                    LayoutReview(page);
                else
                    LayoutWelcome(page);
                return FALSE;
            case WORK_COMPLETE:
                wizard->worker.join();
                wizard->state = wizard->result.state;
                wizard->completed = wizard->state && !wizard->state->HasDriverComponents() &&
                                    (wizard->result.error.empty() || wizard->action == Work::trust);
                wizard->Update(page);
                return TRUE;
            case WM_DRAWITEM:
                if (parameter == IDC_ARTWORK) {
                    wizard->artwork.Draw(*reinterpret_cast<const DRAWITEMSTRUCT*>(data));
                    return TRUE;
                }
                return FALSE;
            case WM_DESTROY:
                if (const auto font = RemovePropW(page, WizardStyle::HEADING_FONT_PROPERTY))
                    DeleteObject(font);
                return TRUE;
            default:
                return FALSE;
            }
        }

        int Run(HINSTANCE instance) {
            INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_WIN95_CLASSES};
            if (!InitCommonControlsEx(&controls))
                return 1;
            Wizard wizard(instance);
            constexpr std::array TEMPLATES{IDD_WELCOME, IDD_REVIEW};
            std::array<PROPSHEETPAGEW, TEMPLATES.size()> pages{};
            for (std::size_t index = 0; index < pages.size(); ++index) {
                auto& page = pages[index];
                page.dwSize = sizeof(page);
                page.dwFlags = PSP_HIDEHEADER;
                page.hInstance = instance;
                page.pszTemplate = MAKEINTRESOURCEW(TEMPLATES[index]);
                page.pfnDlgProc = Page;
                page.lParam = reinterpret_cast<LPARAM>(&wizard);
            }
            PROPSHEETHEADERW sheet{};
            sheet.dwSize = sizeof(sheet);
            sheet.dwFlags = PSH_WIZARD97 | PSH_PROPSHEETPAGE;
            sheet.hInstance = instance;
            const auto title = UiText::Text(UiText::UninstallTitle);
            sheet.pszCaption = title.c_str();
            sheet.nPages = static_cast<UINT>(pages.size());
            sheet.ppsp = pages.data();
            return PropertySheetW(&sheet) == -1 ? 1 : 0;
        }
    }
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    try {
        return Lj1005::Uninstall::Run(instance);
    }
    catch (const std::exception& error) {
        using namespace Lj1005::UiText;
        MessageBoxW(nullptr, Describe(error).c_str(), Text(UninstallTitle).c_str(), MB_OK | MB_ICONERROR);
        return 1;
    }
}
