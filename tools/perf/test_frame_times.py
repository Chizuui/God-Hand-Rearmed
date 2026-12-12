from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

from frame_times import intervals, metrics


class FrameTimesTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.path = Path(temp.name) / "times.csv"

    def capture(self, rows):
        self.path.write_text("seconds,field,interval_ms\n" + rows, encoding="utf-8")
        return self.path

    def test_window_keeps_only_complete_intervals(self):
        path = self.capture("7,1,0\n7.75,2,750\n8,3,250\n8.25,4,250\n8.5,5,250\n9,6,500\n")
        self.assertEqual(intervals(path, warmup=1, duration=1), [250, 250])

    def test_invalid_csv_fails_with_line_number(self):
        path = self.capture("0,1,0\n1,2,nan\n")
        with self.assertRaisesRegex(ValueError, "CSV line 3"):
            intervals(path, warmup=0, duration=None)

    def test_short_capture_cannot_be_compared_as_a_full_window(self):
        path = self.capture("0,1,0\n0.02,2,20\n")
        with self.assertRaisesRegex(ValueError, "capture ends before"):
            intervals(path, warmup=0, duration=1)

    def test_small_captures_and_slow_threshold(self):
        summary = metrics([20, 16, 25, 30], slow_limit=25)
        self.assertEqual(summary, {"samples": 4, "p50 (ms)": 22.5, "p95 (ms)": 30,
                                   "p99 (ms)": 30, "max (ms)": 30, "100ms+ (%)": 0.0, "slow (%)": 25.0})

    def test_single_freeze_is_visible_even_when_p99_is_unchanged(self):
        summary = metrics([16.67] * 199 + [1400], slow_limit=25)
        self.assertEqual(summary["p99 (ms)"], 16.67)
        self.assertEqual(summary["max (ms)"], 1400)
        self.assertEqual(summary["100ms+ (%)"], 0.5)

    def test_cli_compares_actual_capture_schema(self):
        baseline = self.capture("0,1,0\n0.02,2,20\n0.06,3,40\n")
        candidate = baseline.with_name("candidate.csv")
        candidate.write_text("seconds,field,interval_ms\n0,1,0\n0.02,2,20\n0.04,3,20\n", encoding="utf-8")
        script = Path(__file__).with_name("frame_times.py")
        result = subprocess.run([sys.executable, "-I", str(script), str(baseline), str(candidate)],
                                capture_output=True, text=True, check=True)
        self.assertRegex(result.stdout, r"p99 \(ms\)\s+40\.00\s+20\.00\s+-20\.00")
        self.assertRegex(result.stdout, r"slow \(%\)\s+50\.00\s+0\.00\s+-50\.00")


if __name__ == "__main__":
    unittest.main()
