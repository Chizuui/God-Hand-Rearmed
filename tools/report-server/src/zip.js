// The REPORT button's zip (tools/android/java/.../BugReport.java write()), read without trusting it: what the server
// keeps of a report. Central directory only (Java's ZipOutputStream puts the sizes there, not in the local headers),
// stored or deflated entries, no ZIP64 (a report is a few MB).

const text = new TextDecoder(); // bad UTF-8 shows as U+FFFD

export function entries(zip) {
  const v = new DataView(zip.buffer, zip.byteOffset, zip.byteLength);
  let end = -1;
  for (let i = zip.length - 22; i >= 0 && i >= zip.length - 22 - 0xffff; i--)
    if (v.getUint32(i, true) === 0x06054b50) { end = i; break; }
  if (end < 0) throw new Error("not a zip");
  const count = v.getUint16(end + 10, true), dirSize = v.getUint32(end + 12, true), dir = v.getUint32(end + 16, true);
  if (dir + dirSize > end) throw new Error("zip directory out of range");
  const list = [];
  for (let p = dir, n = 0; n < count; n++) {
    if (p + 46 > dir + dirSize || v.getUint32(p, true) !== 0x02014b50) throw new Error("bad zip directory");
    const method = v.getUint16(p + 10, true), size = v.getUint32(p + 20, true), length = v.getUint32(p + 24, true);
    const nameLength = v.getUint16(p + 28, true), local = v.getUint32(p + 42, true);
    const name = text.decode(zip.subarray(p + 46, p + 46 + nameLength));
    if (local + 30 > dir || v.getUint32(local, true) !== 0x04034b50) throw new Error(`bad zip entry ${name}`);
    const start = local + 30 + v.getUint16(local + 26, true) + v.getUint16(local + 28, true);
    if (start + size > dir || !(method === 8 || (method === 0 && size === length))) throw new Error(`bad zip entry ${name}`);
    list.push({ name, method, size, length, start });
    p += 46 + nameLength + v.getUint16(p + 30, true) + v.getUint16(p + 32, true);
  }
  return list;
}

// An entry's first `max` bytes at most (all of it when it is smaller). Inflating stops there, so a zip bomb or a big
// log costs no more than that; an entry that inflates past the length it gives throws.
export async function read(zip, e, max) {
  const data = zip.subarray(e.start, e.start + e.size);
  if (e.method === 0) return data.subarray(0, max);
  const want = Math.min(e.length, max), out = new Uint8Array(want);
  const reader = new Blob([data]).stream().pipeThrough(new DecompressionStream("deflate-raw")).getReader();
  let n = 0, total = 0;
  for (;;) {
    const { done, value } = await reader.read();
    if (done) break;
    total += value.length;
    if (total > e.length) throw new Error(`zip entry ${e.name} is bigger than it says`);
    out.set(value.subarray(0, want - n), n);
    n = Math.min(want, n + value.length);
    if (n === want && want < e.length) { await reader.cancel(); break; }
  }
  return out.subarray(0, n);
}

// device.txt's lines ("app: 0.6.9.14 (60914)", ...), note.txt, the GPU from the game's log, the screenshot, why Android
// ended the game lately (exits.txt) and the end of the log of the session the report is about: after a crash the game
// has restarted before it asks, so that is the one before (main.cpp's rotateLog makes it kamite.1.log).
export async function parseReport(zip, crash = false) {
  const list = entries(zip);
  const find = name => list.find(e => e.name === name);
  const string = async (name, max) => (find(name) ? text.decode(await read(zip, find(name), max)) : "");
  const device = await string("device.txt", 64 << 10);
  if (!/^app: /m.test(device)) throw new Error("no device.txt");
  const field = key => (device.match(new RegExp(`^${key}: (.*)$`, "m")) || [, ""])[1].trim().slice(0, 200);
  const note = (await string("note.txt", 64 << 10)).trim();
  // The logs so far: 140 to 610 KB. Past 1 MB only the first MB is read, so the "end" is that MB's.
  const logs = {};
  const log = async name => (logs[name] ??= await string(name, 1 << 20));
  let gpu = "";
  // The GS's driver line comes ~150 KB into the log (after the boot settings), raylib's GL lines first.
  // GHR's logs are kamite.log, kamite.1.log ..; a recomp's (PS2-ELFRecomp logx) <game>.log, <game>.1.log ..
  const current = (list.find(e => /^logs\/kamite\.log$/.test(e.name)) || list.find(e => /^logs\/[\w-]+\.log$/.test(e.name)) || {}).name || "";
  const previous = current.replace(/\.log$/, ".1.log");
  for (const name of [current, previous]) {
    const text = await log(name);
    const driver = text.match(/^\[pcsx2-gs\] driver: (.+?), id \d+/m) || text.match(/\[RHI-Vulkan\] GPU: (.+?) \(vendor/m);
    const gl = text.match(/> Renderer: (.+)$/m), version = text.match(/> Version: +(.+)$/m);
    gpu = driver ? driver[1] : gl ? gl[1].trim() + (version ? " / " + version[1].trim() : "") : "";
    if (gpu) break;
  }
  const logName = crash && find(previous) ? previous : current;
  let tail = await log(logName);
  if (tail.length > 32 << 10) {
    tail = tail.slice(-32 << 10);
    tail = tail.slice(tail.indexOf("\n") + 1); // from a whole line
  }
  if (find(logName) && find(logName).length > 1 << 20)
    tail += "\n(the log goes on past its first MB: the rest is in the zip)";
  const shot = find("screenshot.jpg");
  return {
    app: field("app"), device: field("device"), android: field("android").replace(/, build .*/, ""),
    chip: field("soc") || field("board"), memory: field("memory"), screen: field("screen"), gpu: gpu.slice(0, 200),
    note: note === "(no note)" ? "" : note.slice(0, 4000), device_txt: device.slice(0, 16 << 10),
    exits: (await string("exits.txt", 16 << 10)).trim(), log_name: find(logName) ? logName : "", log_tail: tail,
    files: list.map(e => [e.name, e.length]),
    screenshot: shot && shot.length <= 8 << 20 ? await read(zip, shot, 8 << 20) : null,
  };
}
