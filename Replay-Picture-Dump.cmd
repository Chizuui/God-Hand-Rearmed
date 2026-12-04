@echo off
rem Rung 5's picture dump (dev builds; claude/rung5-map.md "The picture dump"): replays each case named in
rem cases\picdump.txt twice at 30 and 60 FPS, in cases\picdump\ (a copy of the case: the case's own replay files in
rem cases\ stay as they are), and saves the frames listed there as <case>.<rate>.pic.<frame>.png: run 1's in
rem cases\picdump\run1\, run 2's in cases\picdump\. Double-click it after a build; Claude writes cases\picdump.txt
rem (lines "<case file>.<rate>: 566,600-610") and reads the results.
setlocal enabledelayedexpansion
cd /d "%~dp0"
if not exist cases\picdump.txt (
    echo No cases\picdump.txt: nothing to dump.
    goto :end
)
if not exist cases\picdump mkdir cases\picdump
if not exist cases\picdump\run1 mkdir cases\picdump\run1
del /q cases\picdump\*.* cases\picdump\run1\*.* 2>nul
set "KAMITE_PIC_DUMP=cases\picdump.txt"
for /f "usebackq eol=# tokens=1 delims=:" %%l in ("cases\picdump.txt") do (
    rem the line's case file without its rate: "electricity_check.case.30" -> "electricity_check.case"
    set "CASE=%%~nl"
    if not exist "cases\picdump\!CASE!" if exist "cases\!CASE!" (
        copy /y "cases\!CASE!" "cases\picdump\!CASE!" >nul
        for %%n in (1 2) do (
            for %%r in (0 1) do (
                if %%r==0 (set "RATE=30") else (set "RATE=60")
                echo Replaying !CASE! at !RATE! FPS ^(run %%n of 2^)...
                GHR.exe --headless --replay-case "cases\picdump\!CASE!" --fps60 %%r
                if not "!errorlevel!"=="0" echo   the replay stopped early ^(exit code !errorlevel!^)
            )
            if %%n==1 (
                move /y "cases\picdump\!CASE!.*.png" cases\picdump\run1\ >nul 2>nul
                move /y "cases\picdump\!CASE!.*.pic.bin" cases\picdump\run1\ >nul 2>nul
            )
        )
    )
)
echo Done. Tell Claude: the pictures are in cases\picdump.
:end
pause
