// node tools/report-server/test_zip.mjs [folder of report zips]: parseReport (src/zip.js) over every
// GHR-report-*.zip there (default E:\Project\GodHand\log), one line each, then the checks that must hold.
import { readdirSync, readFileSync } from "node:fs";
import { join } from "node:path";
import { parseReport } from "./src/zip.js";

const folder = process.argv[2] || "E:/Project/GodHand/log";
let worst = 0;
for (const name of readdirSync(folder).filter(n => /^GHR-report-.*\.zip$/.test(n))) {
  const zip = new Uint8Array(readFileSync(join(folder, name)));
  const t = performance.now();
  let r;
  try {
    r = await parseReport(zip);
  } catch (e) { // 20261211-173130 is cut short (no central directory): unzip refuses it too
    console.log(name, "REFUSED:", e.message);
    continue;
  }
  const ms = performance.now() - t;
  worst = Math.max(worst, ms);
  console.log(name, `${ms.toFixed(1)} ms |`, r.app, "|", r.device, "|", r.android, "|", r.chip, "|", r.gpu, "|", r.screen,
              "|", r.screenshot ? `shot ${r.screenshot.length >> 10} KB` : "no shot", "|", JSON.stringify(r.note).slice(0, 60),
              "|", `exits ${r.exits.split("\n").length} lines, ${r.log_name} tail ${r.log_tail.length >> 10} KB`);
  if (!r.app || !r.device) throw new Error(`${name}: no app/device`);
  if (r.log_tail.length > 33 << 10) throw new Error(`${name}: log tail`);
  // A crash report shows the log of the session before (the game restarted to offer it).
  const crash = await parseReport(zip, true);
  if (crash.log_name !== (r.files.some(([f]) => f === "logs/kamite.1.log") ? "logs/kamite.1.log" : "logs/kamite.log"))
    throw new Error(`${name}: crash report's log is ${crash.log_name}`);
}
console.log(`slowest parse ${worst.toFixed(1)} ms`);

// Not a report: refused.
for (const bad of [new Uint8Array(100), new TextEncoder().encode("PK\x05\x06" + "\0".repeat(18))])
  await parseReport(bad).then(() => { throw new Error("a non-report was accepted"); }, () => {});
console.log("ok");
