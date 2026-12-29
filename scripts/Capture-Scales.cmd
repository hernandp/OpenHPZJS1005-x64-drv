@echo off
rem SPDX-License-Identifier: GPL-2.0-or-later
setlocal EnableExtensions DisableDelayedExpansion
cd /d "%~dp0" || exit /b 1
set "platform=XP"
set "queue=HP LaserJet 1005 File QA"
if exist lj1005.exe (
  set "platform=Win10"
  set "queue=Benteveo Scale QA"
)
if not "%~1"=="" set "queue=%~1"
set "only=%~2"
set "out=Results-%platform%-%RANDOM%-%RANDOM%"
mkdir "%out%" || exit /b 1
set "matched="
echo %platform% - FILE: queue "%queue%"
echo Select settings manually in EACH dialog. Plain, simplex, one copy.
echo REt on, all other quality boxes off where available.
echo Win10 shifts in mm. XP uses no shift controls.
if /i "%only%"=="recheck" (
  set "only="
  if /i "%platform%"=="Win10" (
    call :capture landscape-200 A4 Landscape 600 200 0 0 /SCALE || goto failed
    call :capture rotate-050 A4 Landscape 600 050 -5 5 /SCALE || goto failed
  )
  call :capture font-100 A4 Portrait 600 100 0 0 /FONT || goto failed
  call :capture font-200 A4 Portrait 300 200 0 0 /FONT || goto failed
  goto done
)
for %%s in (100 050 200 025 400) do (
  call :capture a4-%%s A4 Portrait 600 %%s 0 0 /SCALE || goto failed
)
for %%s in (100 050 200) do (
  call :capture landscape-%%s A4 Landscape 600 %%s 0 0 /SCALE || goto failed
)
for %%s in (100 050 200) do (
  call :capture letter-%%s Letter Portrait 600 %%s 0 0 /SCALE || goto failed
)
for %%s in (100 050 200) do (
  call :capture draft-%%s A4 Portrait 300 %%s 0 0 /SCALE || goto failed
)
for %%s in (100 050 200) do (
  call :capture flow-%%s A4 Portrait 600 %%s 0 0 /FLOW || goto failed
)
if /i "%platform%"=="XP" goto done
for %%s in (100 050 200) do (
  call :capture shift-%%s A4 Portrait 600 %%s 5 -5 /SCALE || goto failed
)
call :capture rotate-050 A4 Landscape 600 050 -5 5 /SCALE || goto failed
:done
if not defined matched (
  echo Unknown case name. Check the list in START-HERE.txt.
  goto failed
)
echo Finished. Keep the entire folder "%CD%\%out%".
pause
exit /b 0

:capture
if defined only if /i not "%only%"=="%1" exit /b 0
set "matched=yes"
echo.
echo %1 - %2 %3, %4 dpi, scale %5%%, horizontal %6 mm, vertical %7 mm
echo Press a key to open preferences.
pause >nul
CaptureQuality.exe "%queue%" "%out%\%1.prn" %8 %2 %3 %4 %5 > "%out%\%1.txt" 2>&1
if errorlevel 1 (
  type "%out%\%1.txt"
  exit /b 1
)
findstr /B /C:"DPI:" /C:"Printable:" /C:"Pages requested:" /C:"WARNING:" "%out%\%1.txt"
if /i "%platform%"=="Win10" (
  lj1005.exe validate "%out%\%1.prn" >> "%out%\%1.txt" 2>&1
  if errorlevel 1 exit /b 1
)
exit /b 0

:failed
echo Stopped. Keep partial files and read the last log in "%CD%\%out%".
pause
exit /b 1
