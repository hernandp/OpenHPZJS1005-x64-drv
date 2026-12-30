# Changelog

Versions use `major.minor.release`. Windows driver metadata adds a trailing
`.0`. Dates identify when each version was introduced in the repository, not
public release dates. Earlier entries summarize changes made while that version
was current; these were development and tester builds.

## 0.11.0 — 2026-12-27

- Added Scale & Align with a synchronized percentage field and slider (25–400%).
  Alignment corrections retain their physical size. Existing settings upgrade to 100%.
- Scale GDI page metrics before rendering and retain the physical output DPI.
  A4 ruler geometry matches XP at 50% and 200% in the renderer harness.
  Windows 10 and 11 file captures matched XP pagination at 50%, 100% and 200%.
  Windows 10 physical tests covered 25% through 400% and confirmed 50% alignment.
  See [test results](docs/TEST_STATUS.md) for the remaining measurement differences.
- Fix clipping at the bottom of scaled A4 landscape pages at 600 dpi.

### Known bugs

- On Windows 10 and 11 at 300 dpi and 200% scale, Arial text drawn with GDI
  `MM_ANISOTROPIC` can print slightly wider than on XP. The `CaptureQuality`
  sample was 12 dots (1.02 mm) wider despite matching reported font metrics.
  The same text drawn with `MM_TEXT` at an explicit 99-pixel height matched
  XP's width on both systems. Review font sizing and spacing in a future release.

## 0.10.1 — 2026-12-14

- Clarify Benteveo's independent status and the scope of HP support in the project and package documentation, the prerequisite wizard's welcome page, and the About Benteveo tab.
- Describe the prerequisite checks for the package's signing mode on the welcome page.
- Tighten the prerequisite and uninstall wizard layouts and align the About Benteveo artwork with its heading.

## 0.10.0 — 2026-12-11

- Add a Quality tab with 300 and 600 dpi, EconoMode, lighter image halftoning, REt, and black text. The defaults are 600 dpi with REt enabled.
- Keep Quality and Advanced resolution settings synchronized. Save printer defaults and support per-job overrides.
- Use the original HP driver's 300 dpi raster dimensions for A4 and US Letter. Preserve the existing 600 dpi output geometry.
  
## 0.9.1 — 2026-12-06

- Fix repeated blank sheets on US Letter jobs by using the original HP driver's printable area and raster dimensions.
- Verify Letter alignment and mixed Letter/A4 page order in file captures, plus physical Letter and A4 output on Windows 10 22H2 and Windows 11 25H2.

## 0.9.0 — 2026-12-03

- Add a Certum signing mode for pre-production releases, with SHA-256 signatures and RFC 3161 timestamps.
- Verify the release catalog against the expected signer in the prerequisite and uninstall wizards.
- Retain a separate self-signed testing package and tester certificate workflow.

## 0.5.0 — 2026-11-29

- Add Spanish and Simplified Chinese to both wizards and the Alignment and About Benteveo tabs.
- Select the language from Windows display preferences, with English as the fallback.
- Ship all three languages in one mini ZIP.

## 0.4.0 — 2026-11-25

- Add a native uninstall wizard with a removal preview, restart-and-retry guidance and optional tester certificate cleanup.
- Verify the installed driver against the exact package that shipped with the uninstaller. Retain the PowerShell fallback.
- Bring the Windows Add Printer dialog to the foreground before closing the prerequisite wizard.
- Document full removal followed by a fresh Have Disk installation as the upgrade procedure.

## 0.3.0 — 2026-11-23

- Add a matching-package uninstall helper for driver cleanup and optional tester certificate removal.
- Add a native prerequisite wizard for tester trust, HP firmware, and the USB port to select in Have Disk.

## 0.2.0 — 2026-11-20

- Windows 10 support for version 22H2 on x64.
- Add horizontal and vertical alignment controls in Printing Preferences, with shifts up to 200 mm in either direction and a millimeter/inch selector.
- Save default shifts and allow per-job overrides. Shift portrait and landscape output at its original scale. Older saved settings start at zero.
- Add an About Benteveo tab with the project artwork, installed driver version, copyright notice, and full GPL license.
- Include the Printing Preferences plug-in in the signed Have Disk mini ZIP and verify it with the rest of the package.

## 0.1.2 — 2026-11-14

- Retry temporary USB disconnects while awaiting job completion, for up to 30 seconds per interruption.
- Keep recovery cancellable without replaying print data or acknowledging an unconfirmed job.
- Add disconnect, reconnect and retry-timeout trace events and regression coverage.
- Record physical A4 printing, paper-out, cover recovery and five cold-cycle results for the preceding tester package.
- Document remaining USB recovery, sleep/wake, VM and signing acceptance gaps.
- Add this version history to the repository and source archives.

Status: signed tester candidate; timed USB-interruption recovery and its follow-up
were physically validated on November 16, 2026, on build 26300.9974. Public
signing, VM acceptance and broader release checks remain pending.

## 0.1.1 — 2026-09-27

- Add upgrade and rollback recovery to the former Setup installer, later retired.
- Generate consistent Windows binary versions and verify package contents in CI.
- Add support reports, recovery backup procedures and application-printing acceptance records.
- Introduce a dedicated self-signed technical-tester distribution channel.
- Correct PJL job boundaries and expand physical printing diagnostics.
- Make the minimal Have Disk ZIP the official deployment path, with user-supplied firmware.
- Remove legacy Setup deployment tooling and document manual reinstall and complete removal.
- Rename the project and visible driver identity to Benteveo; add the project picture and source license headers.

## 0.1.0 — 2026-09-16

- Introduce the Windows x64 Unidrv renderer, GPD and ZJS/JBIG encoding support.
- Add firmware loading, printer completion monitoring and diagnostic utilities.
- Prepare a package-aware driver and verify installation in a clean Windows VM.
- Add the original native installer with firmware selection and lifecycle checks.
- Validate complete ZJS jobs before direct USB printing.
