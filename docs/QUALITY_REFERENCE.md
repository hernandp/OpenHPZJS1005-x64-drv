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

## Scale & Align reference (0.11.0)

The XP A4 portrait captures use 600 dpi, REt on and the same fixture at
three percentages. Each PRN contains one 4736 × 6817 raster at 600 dpi.
Coordinates below start at the printable origin. The ruler ends are inclusive.

| Scale | XP logical DPI | Physical pixels | Printable pixels | Offset X/Y | Ruler row | Ruler X |
| --- | ---: | --- | --- | ---: | ---: | --- |
| 50% | 300 | 2480 × 3508 | 2381 × 3409 | 50 | 1205 | 118–1299 |
| 100% | 600 | 4961 × 7016 | 4736 × 6817 | 99 | 2409 | 236–2598 |
| 200% | 1200 | 9921 × 14031 | 9524 × 13635 | 198 | 4819 | 472–4735 (clipped) |

The renderer saves the physical DPI and row pitch before updating GDIINFO.
At 100% the existing A4 GPD still reports 4960 × 7016, 4770 × 6826
printable and a 95-dot offset. The x64 driver retains the full A4 sheet
at 600 dpi. Subtract its physical origin before comparing ruler positions.

The render_com test draws the ruler with the returned logical DPI in a GDI
memory DC and passes the physical row to the renderer DLL. Its encoded output
matches the three ruler spans above. A separate memory DC run of the full
fixture matched black text bounds at 50% and 200%. Halftones and the default
font used for the ruler caption differed. Memory DC results cannot verify
Unidrv banding, printer font selection or pagination.

The installed Windows 10 extended run matched all nine XP text-flow pages
after removing the physical origin. All four shifted jobs matched their
unshifted controls after translation. Two issues warranted follow-up.

- At 200% landscape, 68 dots extended into the final 34 logical rows.
  LANDSCAPE_CC270 maps the bottom of the page to the first device columns.
  Scaled A4 now keeps columns 34 through 4769 in landscape and 0 through
  4735 in portrait, before alignment. The 100% path remains unchanged.
- At 300 dpi and 200%, black Arial text occupied x=244..1285 on Windows
  and x=244..1273 on XP. Both had y=253..325 and identical ruler geometry.
  The first letter starts at the same x, but the last digit starts 11 dots
  farther right. This suggests a font sizing or spacing difference. The
  original PRNs do not identify where that difference arises.

Run `Capture-Scales.cmd "queue name" recheck` in the updated kits. The
Windows kit repeats landscape-200 and rotate-050. Both kits use /FONT
for A4 portrait at 600 dpi / 100% and 300 dpi / 200%. Each job reports
font metrics and draws a second Arial sample in MM_TEXT at (236, 2900)
with a 99-dot em. Compare it with the original MM_ANISOTROPIC sample at
(236, 236). Both jobs should report 600 logical dpi. The logged mapped
width is rounded from logical units and can differ from the ink bounds.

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
Physical quality testing is recorded below.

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

### December 11, 2026 physical Quality baseline

The Windows 11 25H2 guest (build 26200.10066) replayed the validated 600 dpi
A4 baseline through the verified tester package's monitor on USB001. The
capture had REt on and all other quality options off. Capture SHA-256 was
`346f501ebf585f4d210c1333dc1db4675cbbe1865b18efc5d3950185cb4cc023`.

The tester observed one fully ejected sheet, correct text and grayscale ramp,
a 99 mm measurement for the 100 mm ruler, and no warning lights. Job 15's
monitor trace reported firmware readiness, setup echo, printer end, and a
completion acknowledgement with no completion failure or unconfirmed status.
The queue finished empty. The trace archive has SHA-256
`99bfdad1e3ba2cd705dc5915b708814c2dd91c645c608f6ea7a26feff6e70a94`.

### December 11, 2026 physical A4 at 300 dpi

Job 16 replayed the validated 300 dpi A4 capture through the same USB001 queue.
Capture SHA-256 was
`62b5f5092739fbb368d2be7db93a31e997507bf76a72a0e769e1a938ea7629e6`.
The tester observed one fully ejected sheet with correct output, a 100 mm
ruler, placement matching the 600 dpi baseline, slightly less sharp text,
and no warning lights. The trace recorded firmware readiness, setup echo,
printer end, and completion acknowledgement. The queue finished empty.
The trace archive has SHA-256
`424c3a6f9b858d00086ec370ed30bdddee85cd092550b73102c4887135d84030`.

### December 11, 2026 physical EconoMode

Job 17 replayed the 600 dpi A4 EconoMode capture through the same USB001 queue.
Capture SHA-256 was
`c2df4a4a8609c55294946d8ff453afebff7ee34ad1e8a4ee4f55b9ad8f997acd`.
The tester observed that the black shapes and text were lighter than the
600 dpi baseline. One sheet fully ejected without warning lights. The trace
recorded printer completion acknowledgement and the queue finished empty.
The trace archive has SHA-256
`b3d875e734a0ac655ba74f991d2fe39f5c1cfd1f3c1bfc1c013a06f655ea5e08`.

### December 11, 2026 physical lighter halftoning

Job 18 replayed the 600 dpi A4 lighter-halftoning capture through USB001.
Capture SHA-256 was
`7a13fb33133d6d5804b4b9b84b18f08ac2bf8c91c9c6481a487820d77cb6b794`.
One sheet fully ejected with no warning lights. The monitor trace recorded
completion acknowledgement and the queue finished empty. The trace archive
has SHA-256 `bee4e45b1d5e309c6b54b1d80441c8bb6b457724478e979361f62bf4da404acd`.

The tester saw no difference in the printed grayscale ramp or solid black
shapes. The decoded ramp used 35,414 fewer black dots, with coverage dropping
from 40.74% to 38.20%. The gray control shape used 7,896 fewer black dots and
the solid black shape was pixel-identical. Physical output completed normally.
A visible lightening effect on this fixture remains unconfirmed.

### December 11, 2026 physical REt off

Job 19 replayed the 600 dpi A4 REt-off capture through USB001. The only
byte difference from the baseline was ZJS item 22 changing from 1 to 0.
Capture SHA-256 was
`f7f502397d5246fd9d3af2df46c76382f96d77fdbbd306ad91d314a59aaf3651`.
The sheet fully ejected without warning lights. The trace recorded completion
acknowledgement and the queue finished empty. The tester saw no difference
in the thin diagonals or small text edges. The trace archive has SHA-256
`f4dd27b21f90098fdd40dc5de050542f2dfd335f3ec539308c379ebfa0f45b07`.

### December 11, 2026 physical black text

Job 20 replayed the 600 dpi A4 black-text capture through USB001. The tester
observed darker gray and blue glyphs, with the grayscale ramp and shapes
looking the same as the baseline. One sheet fully ejected without warning
lights. The trace reported completion acknowledgement and an empty queue.
Capture SHA-256 was
`681015514aa2038ef354f8025a8b12852085e35cab258841aee7769904393c85`.
The trace archive has SHA-256
`b30fe6d54203c421ea38c742dc051a87297d21ddaf38bf8396416555d93d6256`.

The 300 dpi Letter file capture passed. The physical Letter check remains
pending because only A4 stock was available. Comparison with physical XP
reference output also remains pending.

### December 11, 2026 Certum-signed 0.10.0 smoke test

The maintainer confirmed successful installation, physical A4 printing at
600 and 300 dpi, and removal using
`Benteveo-HPLJ1005-x64-0.10.0-certum-signed.zip`. The package was built from
`eaac2b346f355b52ea52109f5a191edf720febac` and has SHA-256
`9899c751baa3a2538a4fb491d850772c055945ec2f40f37e2a9ee13e3c2f817f`.

Physical 300 dpi Letter remains pending until US Letter paper is available.
