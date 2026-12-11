# HP LaserJet 1005 quality reference captures

Use the original HP LaserJet 1005 Windows XP driver on a dedicated local
printer queue using the **FILE:** port. The physical printer can stay off.

## Capture the fixture

Copy `CaptureQuality.exe` into an XP guest folder. From Command Prompt in
that folder, run the probe once per row, changing the output filename.
Replace `HP LaserJet 1005 File QA` with the name of the FILE: queue.

```cmd
CaptureQuality.exe "HP LaserJet 1005 File QA" 01-baseline-a4.prn
```

The probe opens the original driver's preferences for each job, then draws the
same one-page fixture with GDI text, a grayscale bitmap, vector shapes, and a
100 mm ruler. Select plain paper, portrait, one copy and 100% scale. Set all
options to the baseline first, then make the change listed below.

For a saved-preferences check, append `/DEFAULTS` after the output filename.
That capture reads the queue's saved settings without opening a per-job
dialog. Compare it with a normal prompted capture to check that job overrides
leave the queue preferences intact.

| Filename | Change from baseline |
| --- | --- |
| `01-baseline-a4.prn` | A4, 600 dpi, REt on, all other quality checkboxes off |
| `02-300dpi-a4.prn` | Select 300 dpi |
| `03-economode-a4.prn` | Enable EconoMode |
| `04-lighter-halftone-a4.prn` | Enable lighter halftoning |
| `05-ret-off-a4.prn` | Disable REt |
| `06-black-text-a4.prn` | Enable print all text in black |
| `07-300dpi-letter.prn` | Select 300 dpi and US Letter |

Wait for each file to finish writing. Save the probe's console output, including
DPI and printable geometry. Note any checkbox the HP driver changes or disables
automatically. Zip the seven PRNs and the notes for comparison.

## Rebuild and compare

From an x86 MSVC tools prompt in the repository root, build the XP-targeted
probe. Keep the executable and captures in ignored storage.

```cmd
mkdir artifacts\image-quality-xp
cl /nologo /TC /O2 /GS- /Zl /W4 /WX /D_WIN32_WINNT=0x0501 /Fo:artifacts\image-quality-xp\CaptureQuality.obj /Fe:artifacts\image-quality-xp\CaptureQuality.exe tests\capture_quality.c /link /NODEFAULTLIB /ENTRY:CaptureQualityEntry /SUBSYSTEM:CONSOLE,5.01 kernel32.lib user32.lib gdi32.lib shell32.lib winspool.lib
```

On the development host, use Python 3.10 or later and a built Benteveo CLI to
compare each capture against the baseline. The script reports ZJS item changes,
JBIG headers and decoded raster differences. Use `lj1005 decode` for visual or
region-by-region inspection of the resulting one-bit raster.

```powershell
python tests/compare_quality_captures.py --decoder build/Release/lj1005.exe artifacts/image-quality-xp/01-baseline-a4.prn artifacts/image-quality-xp/03-economode-a4.prn
```

The existing XP Letter capture from December 5, 2026 confirms 600 dpi,
REt item 22 set to 1, EconoMode item 23 set to 0, and a 4896 × 6396 JBIG raster.
The Benteveo HP-sized Letter fixture uses the same values and JBIG header. The
two files contain different test pages. The new single-variable captures are
needed to establish which switches affect the raster and the printer commands.

## Results from the December 2026 XP capture set

| Case | ZJS change from baseline | Decoded change |
| --- | --- | --- |
| A4 baseline | 600 dpi, paper 9, REt 1, EconoMode 0 | 4736 × 6817 |
| A4 at 300 dpi | Both DPI fields set to 300 | 2368 × 3409 |
| EconoMode | Item 23 set to 1 | Identical raster |
| Lighter halftoning | Same page items | 138,983 black dots removed, primarily in the image ramp and also in halftoned gray text and fills |
| REt off | Item 22 set to 0 | Identical raster |
| Black text | Same page items | 22,981 black dots added in the gray and blue glyphs only |
| Letter at 300 dpi | Paper 1, both DPI fields set to 300 | 2432 × 3198 |

All captures use a 128-line JBIG stripe and the same coding options. All four
toggle captures preserve the baseline geometry. Both 300 dpi captures have REt
enabled. The driver keeps Benteveo's existing 600 dpi A4 and Letter layouts,
uses the XP printable raster dimensions at 300 dpi, and leaves nominal paper
sizes unchanged. Confirm 300 dpi placement and scale on matching stock.

Benteveo uses GDI's lower-ink halftoning for lighter tones. Its pattern can
differ from the original XP driver's pattern. The black text option changes
the GDI glyph foreground and preserves the background and graphics. Text an
application sends as an image or vector outlines follows the graphics path.

## Windows 10 queue-creation investigation

On Windows 10 22H2 build 19045.6466 the full Quality QA ZIP, SHA-256
`f2d2014f98dcb54fe143045b48f04b41bd8d4009448a17720abed3fd97afe395`,
staged and registered the driver. Creating a `FILE:` queue returned Windows
error 1003. A signed control with the released 600 dpi GPD and matching
plug-in code and resources created the queue successfully. The control ZIP
SHA-256 was `5f5dd16f8bef572cc261595a9661707da8bba2a3ede7ac9a5248015d09d6160e`.

The revised definition declares Resolution before the dependent paper options
and supplies each paper's released printable area and origin directly. A
resolution switch overrides the applicable values at 300 dpi. The revised
ZIP requires its own clean queue-creation and file-output checks.

## Windows 10 Quality captures

The revised GPD in the QA ZIP with SHA-256
`ef870035dfde789150b8800f6389d94c91825d934e2901935efe9e86aaa370eb`
created a `FILE:` queue on Windows 10 22H2 build 19045.6466. The A4 baseline
used 600 dpi and REt on. EconoMode and REt each changed only the corresponding
ZJS item. Lighter halftoning removed 44,313 dots and black-text mode added
26,372 dots. The 300 dpi Letter capture selected through Advanced matched the
XP raster size of 2432 × 3198.

The Quality dropdown reported an error on this build and its A4 300 dpi
attempt stayed at 600 dpi. The follow-up build passes the active document
DEVMODE explicitly to Unidrv's configuration helper. On Windows 10, Quality
then accepted 300 dpi while Advanced still displayed 600 dpi in the same
preferences session.

The native-option QA ZIP with SHA-256
`5e2c15c095aaf5a3b5dfedd244aa193656359231d45b8befe18c964b6b53691b` verified the
installed `FILE:` queue in the same VM, but the probe returned before the
baseline Printing Preferences dialog appeared. That probe grouped dialog
failure, cancellation and a rejected capture configuration under one message.
The updated probe reports each operation separately. `CaptureQuality.exe
"Benteveo Quality QA" /CHECK` can open and accept the preferences without
submitting a print job.

### December 11, 2026 resolution synchronization retest

The tester ZIP with SHA-256
`e12f689643ff863f5d824f6d49a4f467b8b46ad8ec3534fdfd8cca92cb83bf06` completed
Unidrv's two-call option registration. On Windows 10 22H2 build 19045.6466,
the tester confirmed that Printing Preferences opened and that changing either
Quality or Advanced updated the other in the same session.

The `FILE:` queue produced the three jobs below. Both ZJS DPI fields agreed,
and the ZJS video and raster dimensions matched the decoded JBIG dimensions.

| Capture | DPI | Raster |
| --- | --- | --- |
| `01-baseline-a4.prn` | 600 × 600 | 4960 × 7016 |
| `02-300dpi-a4.prn` | 300 × 300 | 2368 × 3409 |
| `07-300dpi-letter.prn` | 300 × 300 | 2432 × 3198 |

The 600 dpi A4 capture had REt enabled, EconoMode disabled, and was byte-for-byte
identical to the earlier revised GPD capture. The capture archive
`Win19045-Quality-QA-bf5c54c8.zip` has SHA-256
`1458a12607cff25fec3ea6abe52233a8c6a299abe5ad924ff0f6f26d91826d26`.

### December 11, 2026 Windows 10 saved preferences

On the same tester ZIP and Windows 10 build, Apply saved 300 dpi, REt off,
EconoMode on, lighter halftoning on, and black text on. The tester confirmed
all five controls after reopening Printing Preferences. The default-settings
captures after Apply and Cancel and after reopening and canceling again were
byte-for-byte identical. Both contained 300 dpi, REt off, and EconoMode on.

The one-job override produced 600 dpi, EconoMode off, and a raster identical
to the 600 dpi baseline. Its only difference from the baseline was ZJS item 22:
REt remained off. The capture archive `Win19045-Quality-Preferences-2f3f4103.zip`
has SHA-256 `6431014fab5769ed9df5c78f855d1118ad19df962d0c87f0ba517672ed1ac7d6`.

On the targeted retry, the job produced 600 dpi with REt on and EconoMode off.
It was byte-for-byte identical to the original 600 dpi baseline. The default
captures before and after the job were byte-for-byte identical to the saved
300 dpi capture. The script restored the 600 dpi QA baseline and verified that
the `FILE:` queue was empty. All four retry streams passed `lj1005 validate`.
The retry archive `Win19045-Quality-Preferences-8615f447.zip` has SHA-256
`0c3f4a09715cb4311a14656bebf2823d207236468d7be0dbeceaa92d95b26a3`.
Physical quality tests remain pending for this package.

### December 11, 2026 Windows 11 QA setup

The Windows 11 25H2 guest (build 26200.10066) read and verified the same ZIP
over VMware shared folders. The transcript in
`Win26200-Quality-Preferences-3f0cbf39.zip` records `Import-Certificate`
returning `0x80070005` before the driver was staged. The QA script now checks
the extracted tester certificate's pinned hash, reports the target store,
and uses Windows `certutil` for the consented import. The driver ZIP is
unchanged.

The next setup attempt reached `LocalMachine\TrustedPublisher`. `certutil`
reported that it could not open the existing store and returned `0x80070002`.
The transcript archive `Win26200-Quality-Preferences-b14d5db7.zip` has SHA-256
`2150de994d414746b1ddd3dc54113e61a80b7c6ac7d802e80e8b823886c358e2`.
The QA script retried with store creation. `certutil` reported a successful
import, but the subsequent PowerShell `Cert:` lookup did not find the entry.
The transcript archive `Win26200-Quality-Preferences-7c05a010.zip` has SHA-256
`bd31d9de8642cb24481fe868a61ffb7a452b3966210b89119bec7026972fcde9`.
The QA script then exported the certificate by thumbprint from each machine
store with `certutil -store`, checked its pinned SHA-256, verified the catalog,
and staged the driver successfully.

### December 11, 2026 Windows 11 Quality acceptance

On Windows 11 25H2 build 26200.10066, the tester ZIP with SHA-256
`e12f689643ff863f5d824f6d49a4f467b8b46ad8ec3534fdfd8cca92cb83bf06` passed the
dedicated `FILE:` queue sequence. The tester confirmed the fresh Quality
defaults, the saved settings after reopening, and DPI synchronization in
both directions between the Quality and Advanced dialogs.

All 13 captured jobs passed `lj1005 validate` and JBIG decoding. Apply saved
the 300 dpi settings. Cancel and the per-job override preserved them byte for
byte. The 600 dpi per-job override and restored queue baseline matched the
original Windows 11 baseline. The 300 dpi captures measured 2368 × 3409 pixels
on A4 and 2432 × 3198 pixels on Letter.

Enabling EconoMode changed only ZJS item 23. Disabling REt changed only item 22.
Both preserved the decoded raster. Lighter halftoning removed 44,312 black
dots, and the black-text option added 26,371. The QA queue finished empty.
The evidence archive `Win26200-Quality-Preferences-3cdacccb.zip` has SHA-256
`5e167b2c52964199f0d7b1db4ea73daabeb648b519d82254e8bdf0446a4c1154`.
