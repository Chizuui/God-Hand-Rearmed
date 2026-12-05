@echo off
rem Replays every test case twice with this build, run 1 live (as GHR.ini says: live in dev replays) and run 2 GS-only
rem (KAMITE_NATIVE_RENDER=0), back to back per case: the GS-thread A / B in the same conditions (tech deck rung5-map.md)
rem and Twice's checks between the two runs (RAM, pictures); live without its dev checks. Double-click it.
setlocal
cd /d "%~dp0"
del /q cases\*.case.build 2>nul
set RUNS=2
set AB=1
call "%~dp0Replay-Cases.cmd" ab
pause
