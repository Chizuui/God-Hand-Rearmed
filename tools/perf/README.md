# tools/perf: where the game thread's time goes (rung 1 of claude/native-next.md)

A dev build with the PC sampler on (`KAMITE_PC_SAMPLE=<seconds>`; `KAMITE_PC_STACKS=0` leaves the chains out) writes
the game thread's guest call chains beside each replayed case: `<case>.<30|60>.stacks.txt` (folded stacks, rewritten
every second; outside replays `logs\stacks_<pid>.txt`). Then:

    python3 tools/perf/subsystems.py <cases folder> [--top 30] [--flame flame.svg] [--rate 30|60]

- `subsystems.csv`: the rules that put a guest function in a subsystem (address, range, idantony module, name).
- `idantony_modules.csv`: EE address -> the idantony/godhand-windows (MIT) file that reimplements it, written by
  `import_idantony.py <checkout>` (facts only: which system an address belongs to).

## Compare Android frame pacing before changing the renderer

Add `PS2X_FRAME_TIMES=logs/frame-times.csv` under `[Runtime]` in the play folder's `GHR.ini`.
Play a fixed route, close GHR, then pull and rename the CSV before the next run (GHR replaces it).
Use the same phone, game route, render scale and FPS setting for both captures, with enough rows
to cover the chosen warm-up and measurement window.

    python3 -I tools/perf/frame_times.py baseline.csv candidate.csv --fps 60 --warmup 10 --duration 60

Use `--fps` for the target **present** rate of the capture. The tool shows median and tail intervals,
the worst gap, the share at or above 100 ms, and the share over 1.5× the target interval. Negative
deltas mean shorter intervals or fewer slow samples. The PCSX2 backend traces GS VSync calls, which
can include a skipped present. The CSV does not measure GPU time or unique images actually displayed.
To see a single capture, omit the candidate. Remove the INI diagnostic after collecting data.

Android's Vulkan surface requests a display mode compatible with the guest's 59.94 Hz field cadence
on Android 11 and higher. Android can ignore the hint. It does not change the game's FPS option or
force a screen mode. To compare against the system's default behavior, add
`PS2X_ANDROID_FRAME_RATE_HINT=0` in `[Runtime]` and restart.
