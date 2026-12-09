@echo off
rem Replays every test case twice with this build, both live without the dev checks (as play runs): run 1 with the port's
rem own textures (KAMITE_NATIVE_TEXTURES=2, the swap's step 1), run 2 with the GS cache's (=0), back to back per case: the
rem GS-thread A / B of the textures alone (tools/perf/ab.py --textures; the tech deck's claude/swap-plan.md). Double-click it.
setlocal
cd /d "%~dp0"
del /q cases\*.case.build 2>nul
set RUNS=2
set ABTEX=1
call "%~dp0Replay-Cases.cmd" ab
pause
