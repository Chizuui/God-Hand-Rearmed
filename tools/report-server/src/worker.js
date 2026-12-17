// GHR's bug report server. The APK's REPORT button posts its zip here (BugReport.java); the developers read the reports
// on the dashboard (/, /r/<id>) or with tools/reports/fetch_reports.py (/api/reports). Its secrets (wrangler.jsonc):
//   UPLOAD_KEY_SHA256   SHA-256 of the APK's key. Anyone can pull it out of an APK, so it may only add a report.
//   ADMIN_USER, ADMIN_PASSWORD  the dashboard's login; the password as PBKDF2 (password_hash.py), never itself.
//   ADMIN_TOKEN_SHA256  SHA-256 of the scripts' token (Authorization: Bearer <token>).
//   SESSION_KEY         random: signs the login cookie and hashes the senders' addresses (kept only as that hash).
// A report's zip and screenshot come from anyone with the APK: shown as escaped text and served as files, never run.
import { parseReport } from "./zip.js";

const MAX_ZIP = 16 << 20;       // the testers' zips so far: 35 KB to 2.6 MB (a 32 MB RAM dump deflates to ~2 MB)
const MAX_STORED = 1.5 * 2 ** 30; // the zips kept in R2, at most (the user's cap): past it uploads are refused (507: the APK then offers its share sheet)
const BAD_UPLOADS = 10;         // refused uploads from one address in 15 minutes, then all its uploads wait (good ones never count)
const SESSION_DAYS = 30;
const COLUMNS = "id, received, name, game, kind, status, app, device, android, chip, gpu, screen, memory, note, size, has_shot";
const SAFE = { "X-Content-Type-Options": "nosniff", "Referrer-Policy": "no-referrer", "Cache-Control": "no-store", "X-Robots-Tag": "noindex" };

export default {
  async fetch(request, env) {
    try {
      return await route(request, env, new URL(request.url));
    } catch (e) {
      console.error(e.stack || String(e));
      return json({ error: "server error" }, 500);
    }
  },
};

async function route(request, env, url) {
  const path = url.pathname, method = request.method;
  if (path === "/api/reports" && method === "POST")
    return upload(request, env, url);
  if (path === "/login")
    return login(request, env);
  if (!(await isAdmin(request, env)))
    return path.startsWith("/api/") ? json({ error: "unauthorized" }, 401) : redirect("/login");
  // The dashboard's forms: a cookie alone must not do it (SameSite=Lax already keeps other sites' POSTs out).
  // Firefox sends "Origin: null" under Referrer-Policy: no-referrer, so Sec-Fetch-Site decides when the browser sends it.
  const site = request.headers.get("Sec-Fetch-Site");
  if (method === "POST" && (site ? site !== "same-origin" : request.headers.get("Origin") !== url.origin))
    return json({ error: "cross-site form" }, 403);

  let m = path.match(/^\/api\/reports(?:\/(\d+)(\/zip|\/screenshot)?)?$/);
  if (m) {
    const id = Number(m[1]);
    if (!m[1] && method === "GET")
      return json(await list(env, url.searchParams));
    if (m[1] && m[2] && method === "GET")
      return file(env, id, m[2] === "/zip");
    if (m[1] && !m[2] && method === "GET") {
      const report = await get(env, id);
      return report ? json(report) : json({ error: "no such report" }, 404);
    }
    if (m[1] && !m[2] && method === "PATCH") {
      const { status } = await request.json().catch(() => ({}));
      if (!(await setStatus(env, id, status)))
        return json({ error: "status must be open or done, of a report that exists" }, 400);
      return json(await get(env, id));
    }
    if (m[1] && !m[2] && method === "DELETE")
      return json({ deleted: await remove(env, id) });
  }
  if (path === "/" && method === "GET")
    return listPage(env, url.searchParams);
  if ((m = path.match(/^\/r\/(\d+)$/)) && method === "GET")
    return reportPage(env, Number(m[1]));
  if ((m = path.match(/^\/r\/(\d+)\/(open|done|delete)$/)) && method === "POST") {
    if (m[2] === "delete") {
      await remove(env, Number(m[1]));
      return redirect("/");
    }
    await setStatus(env, Number(m[1]), m[2]);
    return redirect(`/r/${m[1]}`);
  }
  if (path === "/logout" && method === "POST")
    return redirect("/login", { "Set-Cookie": sessionCookie("", 0) });
  return json({ error: "not found" }, 404);
}

// ---- the APK's upload: no limit on good reports. A wrong key, size or zip is a failure, and an address with
// BAD_UPLOADS of them in 15 minutes is refused until they age out. Then room left, then a zip that reads as a report.

async function upload(request, env, url) {
  const sender = await senderOf(request, env), now = Date.now();
  const seen = await env.DB.prepare(
    `SELECT (SELECT COUNT(*) FROM failures WHERE what = 'upload' AND sender = ? AND at > ?) AS bad,
            (SELECT COALESCE(SUM(size), 0) FROM reports) AS stored`)
    .bind(sender, now - 15 * 60e3).first();
  if (seen.bad >= BAD_UPLOADS)
    return json({ error: "too many refused reports from this address: try again in 15 minutes" }, 429);
  const refuse = async (error, status) => (await failed(env, "upload", sender, now), json({ error }, status));
  if (!(await matches(request.headers.get("X-Upload-Key"), env.UPLOAD_KEY_SHA256)))
    return refuse("bad upload key", 403);
  const length = Number(request.headers.get("Content-Length"));
  if (!length)
    return refuse("Content-Length needed", 411);
  if (length > MAX_ZIP)
    return refuse(`the report is over ${MAX_ZIP >> 20} MB`, 413);
  if (seen.stored + length > MAX_STORED)
    return json({ error: "the report server is full" }, 507);
  const zip = new Uint8Array(await request.arrayBuffer());
  if (zip.length > MAX_ZIP)
    return refuse(`the report is over ${MAX_ZIP >> 20} MB`, 413);
  const kind = url.searchParams.get("kind") === "crash" ? "crash" : "bug";
  // Which game: GHR's APK sends none; a recomp's sends its package (com.ps2recomp.godhand).
  const game = /^[a-z][a-z0-9_.]{0,63}$/.test(url.searchParams.get("game") || "") ? url.searchParams.get("game") : "ghr";
  let r;
  try {
    r = await parseReport(zip, kind === "crash");
  } catch (e) {
    return refuse("not a GHR report zip: " + e.message, 400);
  }
  const asked = url.searchParams.get("name") || "";
  const name = /^[A-Za-z0-9]{1,32}-report-\d{8}-\d{6}\.zip$/.test(asked) ? asked : `GHR-report-${stamp()}.zip`;
  const id = await env.DB.prepare(
    `INSERT INTO reports (received, name, game, kind, app, device, android, chip, gpu, screen, memory, note, device_txt, files, size, has_shot, sender,
                          exits, log_name, log_tail)
     VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?) RETURNING id`)
    .bind(new Date(now).toISOString(), name, game, kind, r.app, r.device, r.android, r.chip, r.gpu, r.screen, r.memory, r.note,
          r.device_txt, JSON.stringify(r.files), zip.length, r.screenshot ? 1 : 0, sender, r.exits, r.log_name, r.log_tail)
    .first("id");
  try {
    await env.FILES.put(`${id}.zip`, zip, { httpMetadata: { contentType: "application/zip" } });
    if (r.screenshot)
      await env.FILES.put(`${id}.jpg`, r.screenshot, { httpMetadata: { contentType: "image/jpeg" } });
  } catch (e) {
    await env.DB.prepare("DELETE FROM reports WHERE id = ?").bind(id).run();
    throw e;
  }
  return json({ id }, 201);
}

// The phone names its zip by its own clock; a name that is not one of those gets the server's, in WIB.
function stamp() {
  return new Date(Date.now() + 7 * 3600e3).toISOString().replace(/[-:]/g, "").replace("T", "-").slice(0, 15);
}

// ---- the developers' side

const bytes = s => new TextEncoder().encode(s);
const hex = buffer => [...new Uint8Array(buffer)].map(b => b.toString(16).padStart(2, "0")).join("");
const sha256 = async value => hex(await crypto.subtle.digest("SHA-256", bytes(value)));

function same(a, b) {
  const x = bytes(a || ""), y = bytes(b || "");
  return x.length > 0 && x.length === y.length && crypto.subtle.timingSafeEqual(x, y);
}

async function matches(value, hash) {
  return !!value && same(await sha256(value), (hash || "").trim().toLowerCase());
}

async function hmac(env, text) {
  const key = await crypto.subtle.importKey("raw", bytes(env.SESSION_KEY || ""), { name: "HMAC", hash: "SHA-256" }, false, ["sign"]);
  return hex(await crypto.subtle.sign("HMAC", key, bytes(text)));
}

// Who sent it, without keeping the address: the same address gives the same 16 hex digits.
async function senderOf(request, env) {
  return (await hmac(env, "ip:" + (request.headers.get("CF-Connecting-IP") || "?"))).slice(0, 16);
}

// A wrong login or a refused upload, kept a day (the lockouts look back 15 minutes and an hour).
async function failed(env, what, sender, now) {
  await env.DB.batch([
    env.DB.prepare("INSERT INTO failures (at, sender, what) VALUES (?, ?, ?)").bind(now, sender, what),
    env.DB.prepare("DELETE FROM failures WHERE at < ?").bind(now - 86400e3),
  ]);
}

// ADMIN_PASSWORD is pbkdf2$<iterations>$<salt hex>$<hash hex> (password_hash.py).
// ponytail: 20k iterations keeps a login inside the free plan's 10 ms of CPU; what holds off guessing is login()'s lockout.
async function passwordMatches(env, password) {
  const [kind, iterations, salt, hash] = (env.ADMIN_PASSWORD || "").split("$");
  if (kind !== "pbkdf2" || !hash || !password)
    return false;
  const key = await crypto.subtle.importKey("raw", bytes(password), "PBKDF2", false, ["deriveBits"]);
  const bits = await crypto.subtle.deriveBits(
    { name: "PBKDF2", hash: "SHA-256", salt: new Uint8Array(salt.match(/../g).map(h => parseInt(h, 16))), iterations: Number(iterations) },
    key, 256);
  return same(hex(bits), hash);
}

function cookie(request, name) {
  const found = (request.headers.get("Cookie") || "").split(/;\s*/).find(c => c.startsWith(name + "="));
  return found ? found.slice(name.length + 1) : "";
}

// The login cookie: <expiry ms>.<HMAC of the user, the expiry and the password's hash>. A new password or SESSION_KEY
// ends every session.
const signed = (env, expires) => hmac(env, `session:${env.ADMIN_USER}:${expires}:${env.ADMIN_PASSWORD}`);

function sessionCookie(value, maxAge) {
  return `ghr_session=${value}; Path=/; Max-Age=${maxAge}; HttpOnly; Secure; SameSite=Lax`;
}

async function isAdmin(request, env) {
  const auth = request.headers.get("Authorization") || "";
  if (auth.startsWith("Bearer "))
    return matches(auth.slice(7).trim(), env.ADMIN_TOKEN_SHA256);
  const [expires, signature] = cookie(request, "ghr_session").split(".");
  return Number(expires) > Date.now() && same(signature, await signed(env, expires));
}

// Wrong logins are kept a day: 5 from one address in 15 minutes, or 20 from everyone in an hour, and logging in stops
// until they age out (the scripts' token still works meanwhile).
async function login(request, env) {
  if (request.method !== "POST")
    return loginPage("");
  const sender = await senderOf(request, env), now = Date.now();
  if (!(await env.LIMIT.limit({ key: "login:" + sender })).success)
    return loginPage("Terlalu banyak percobaan. Tunggu semenit.", 429);
  const wrong = await env.DB.prepare(
    "SELECT COALESCE(SUM(sender = ? AND at > ?), 0) AS mine, COUNT(*) AS everyone FROM failures WHERE what = 'login' AND at > ?")
    .bind(sender, now - 15 * 60e3, now - 3600e3).first();
  if (wrong.mine >= 5 || wrong.everyone >= 20)
    return loginPage("Login dikunci sementara karena terlalu banyak percobaan salah. Coba lagi nanti.", 429);
  const form = await request.formData().catch(() => new FormData());
  const passwordOk = await passwordMatches(env, String(form.get("password") || ""));
  if (!(same(String(form.get("username") || "").trim(), env.ADMIN_USER) && passwordOk)) {
    await failed(env, "login", sender, now);
    return loginPage("Username atau password salah.", 403);
  }
  const expires = now + SESSION_DAYS * 86400e3;
  return redirect("/", { "Set-Cookie": sessionCookie(`${expires}.${await signed(env, expires)}`, SESSION_DAYS * 86400) });
}

// ?since=<id> (ids above it) or ?since=<ISO time> (received after it): oldest first, for fetch_reports.py. Otherwise
// newest first, ?before=<id> for the next page. Filters: status, kind, device, gpu (exact), q (in note/phone/GPU/chip/app).
async function list(env, q) {
  const where = [], args = [];
  const since = q.get("since") || "";
  if (since) {
    where.push(/^\d+$/.test(since) ? "id > ?" : "received > ?");
    args.push(/^\d+$/.test(since) ? Number(since) : since);
  }
  if (/^\d+$/.test(q.get("before") || "")) {
    where.push("id < ?");
    args.push(Number(q.get("before")));
  }
  for (const key of ["status", "game", "kind", "device", "gpu"])
    if (q.get(key)) {
      where.push(`${key} = ?`);
      args.push(q.get(key));
    }
  if (q.get("q")) {
    where.push("instr(lower(note || ' ' || device || ' ' || gpu || ' ' || chip || ' ' || app), lower(?)) > 0");
    args.push(q.get("q"));
  }
  const limit = Math.min(Math.max(Number(q.get("limit")) || 100, 1), 500);
  const sql = `SELECT ${COLUMNS} FROM reports ${where.length ? "WHERE " + where.join(" AND ") : ""}
               ORDER BY id ${since ? "ASC" : "DESC"} LIMIT ${limit}`;
  return (await env.DB.prepare(sql).bind(...args).all()).results;
}

async function get(env, id) {
  const row = await env.DB.prepare("SELECT * FROM reports WHERE id = ?").bind(id).first();
  if (row)
    row.files = JSON.parse(row.files || "[]");
  return row;
}

async function setStatus(env, id, status) {
  if (status !== "open" && status !== "done")
    return false;
  return (await env.DB.prepare("UPDATE reports SET status = ? WHERE id = ?").bind(status, id).run()).meta.changes > 0;
}

async function remove(env, id) {
  const gone = (await env.DB.prepare("DELETE FROM reports WHERE id = ?").bind(id).run()).meta.changes > 0;
  if (gone)
    await env.FILES.delete([`${id}.zip`, `${id}.jpg`]);
  return gone;
}

async function file(env, id, zip) {
  const name = await env.DB.prepare("SELECT name FROM reports WHERE id = ?").bind(id).first("name");
  const object = name && (await env.FILES.get(zip ? `${id}.zip` : `${id}.jpg`));
  if (!object)
    return json({ error: zip ? "no such report" : "no screenshot" }, 404);
  return new Response(object.body, {
    headers: {
      ...SAFE,
      "Content-Type": zip ? "application/zip" : "image/jpeg",
      "Content-Length": String(object.size),
      ...(zip ? { "Content-Disposition": `attachment; filename="${name}"` } : { "Cache-Control": "private, max-age=86400" }),
    },
  });
}

// ---- responses and pages

function json(data, status = 200) {
  return new Response(JSON.stringify(data, null, 1), { status, headers: { ...SAFE, "Content-Type": "application/json; charset=utf-8" } });
}

function redirect(location, headers = {}) {
  return new Response(null, { status: 303, headers: { ...SAFE, Location: location, ...headers } });
}

const esc = s => String(s ?? "").replace(/[&<>"']/g, c => `&#${c.charCodeAt(0)};`);
const when = iso => new Date(iso).toLocaleString("id-ID", { timeZone: "Asia/Jakarta", dateStyle: "medium", timeStyle: "short" });
const kindName = kind => (kind === "crash" ? "Crash" : "Bug");
const gameName = game => (game === "ghr" ? "GHR" : game === "com.ps2recomp.godhand" ? "Recomp" : game);
const version = app => String(app || "").replace(/ \(.*\)$/, "");
const kb = n => (n >= 1 << 20 ? `${(n / (1 << 20)).toFixed(1)} MB` : `${Math.max(1, Math.round(n / 1024))} KB`);
const title = r => `#${r.id} [${kindName(r.kind)}] ${(r.note || "(tanpa catatan)").split("\n")[0].slice(0, 120)}`;

const CSS = `
:root{color-scheme:dark;--bg:#0b0f17;--panel:#121826;--line:#1f2738;--text:#e8ebf2;--dim:#8a93a6;--accent:#f5c842}
*{box-sizing:border-box}
body{margin:0;background:var(--bg);color:var(--text);font:15px/1.5 system-ui,-apple-system,"Segoe UI",Roboto,sans-serif}
main{max-width:1180px;margin:0 auto;padding:20px 20px 64px}
a{color:var(--accent);text-decoration:none}a:hover{text-decoration:underline}
:focus-visible{outline:2px solid var(--accent);outline-offset:2px}
h1{font-size:22px;margin:18px 0 20px;overflow-wrap:anywhere}h2{font-size:16px;margin:32px 0 8px}
.top{display:flex;justify-content:space-between;align-items:center;gap:12px;flex-wrap:wrap}
.actions{display:flex;gap:8px;flex-wrap:wrap}.actions form{margin:0}
button{font:inherit;font-weight:600;border-radius:8px;padding:6px 16px;border:1px solid var(--line);background:#1a2233;color:var(--text);cursor:pointer}
button:hover{border-color:var(--dim)}.primary{background:var(--accent);border-color:var(--accent);color:#16130a}
.shot{display:block;width:100%;border-radius:12px;background:#000}
.facts{border-collapse:collapse;margin-top:24px}.facts th{color:var(--dim);font-weight:400;text-align:left;padding:5px 48px 5px 0;vertical-align:top;white-space:nowrap}.facts td{padding:5px 0;overflow-wrap:anywhere}
pre{background:var(--panel);border:1px solid var(--line);border-radius:8px;padding:12px;white-space:pre-wrap;overflow-wrap:anywhere;font-size:13px;margin:0}
.log{max-height:460px;overflow:auto}
.card{display:flex;gap:14px;background:var(--panel);border:1px solid var(--line);border-radius:10px;padding:12px;margin-bottom:10px;color:inherit}
.card:hover{border-color:var(--dim);text-decoration:none}.card b{display:block;overflow-wrap:anywhere}
.card img,.noshot{width:170px;flex:none;align-self:flex-start;border-radius:6px;background:#000}
.noshot{display:grid;place-items:center;aspect-ratio:20/9;font-size:13px}
@media(max-width:600px){.card{flex-direction:column}.card img,.noshot{width:100%}}
.badge{display:inline-block;font-size:12px;font-weight:600;padding:1px 9px;border-radius:999px;background:#273047;white-space:nowrap}
.crash{background:#5a1f26;color:#ffb3b8}.done{background:#1d3b2a;color:#9be3b5}
.filters{display:flex;gap:8px;flex-wrap:wrap;margin:8px 0 16px}
input,select{font:inherit;background:var(--panel);color:var(--text);border:1px solid var(--line);border-radius:8px;padding:6px 10px;max-width:260px}
.dim{color:var(--dim)}.nowrap{white-space:nowrap}
.login{max-width:360px;margin:12vh auto}.login input{width:100%;max-width:none;margin:8px 0 12px}
`;

// Forms with data-confirm ask first; selects with data-auto send their form when changed; pre data-end opens at its end.
const JS = `for(const f of document.querySelectorAll("form[data-confirm]"))f.addEventListener("submit",e=>{if(!confirm(f.dataset.confirm))e.preventDefault()});
for(const s of document.querySelectorAll("select[data-auto]"))s.addEventListener("change",()=>s.form.submit());
for(const p of document.querySelectorAll("pre[data-end]"))p.scrollTop=p.scrollHeight;`;

function page(name, body, status = 200) {
  const nonce = crypto.randomUUID();
  return new Response(
    `<!doctype html><html lang="id"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">` +
    `<title>${esc(name)}</title><style nonce="${nonce}">${CSS}</style></head><body><main>${body}</main>` +
    `<script nonce="${nonce}">${JS}</script></body></html>`, {
      status,
      headers: {
        ...SAFE, "Content-Type": "text/html; charset=utf-8",
        "Content-Security-Policy": `default-src 'none'; img-src 'self'; style-src 'nonce-${nonce}'; script-src 'nonce-${nonce}'; ` +
                                   "form-action 'self'; base-uri 'none'; frame-ancestors 'none'",
      },
    });
}

function loginPage(message, status = 200) {
  return page("Masuk: laporan GHR", `<form class="login" method="post" action="/login"><h1>Laporan GHR</h1>
    <label for="username">Username</label><input id="username" name="username" autocomplete="username" required autofocus>
    <label for="password">Password</label><input id="password" name="password" type="password" autocomplete="current-password" required>
    ${message ? `<p class="dim" role="alert">${esc(message)}</p>` : ""}<button class="primary">Masuk</button></form>`, status);
}

async function listPage(env, q) {
  const [rows, devices, gpus, games, counts] = await Promise.all([
    list(env, q),
    env.DB.prepare("SELECT DISTINCT device FROM reports WHERE device != '' ORDER BY device").all(),
    env.DB.prepare("SELECT DISTINCT gpu FROM reports WHERE gpu != '' ORDER BY gpu").all(),
    env.DB.prepare("SELECT DISTINCT game FROM reports ORDER BY game").all(),
    env.DB.prepare("SELECT COUNT(*) AS n, COALESCE(SUM(status = 'open'), 0) AS open FROM reports").first(),
  ]);
  const select = (key, label, values) => `<select name="${key}" data-auto aria-label="${label}"><option value="">${label}: semua</option>` +
    values.map(([v, text]) => `<option value="${esc(v)}"${q.get(key) === v ? " selected" : ""}>${esc(text)}</option>`).join("") + "</select>";
  const more = new URLSearchParams(q);
  more.set("before", rows.length ? rows[rows.length - 1].id : 0);
  return page("Laporan GHR", `
    <div class="top"><h1>Laporan GHR <span class="dim">· ${counts.n} laporan, ${counts.open} terbuka</span></h1>
      <form method="post" action="/logout"><button>Keluar</button></form></div>
    <form class="filters" method="get" action="/">
      ${select("status", "Status", [["open", "Terbuka"], ["done", "Selesai"]])}
      ${select("game", "Game", games.results.map(r => [r.game, gameName(r.game)]))}
      ${select("kind", "Jenis", [["bug", "Bug"], ["crash", "Crash"]])}
      ${select("device", "HP", devices.results.map(r => [r.device, r.device]))}
      ${select("gpu", "GPU", gpus.results.map(r => [r.gpu, r.gpu]))}
      <input type="search" name="q" value="${esc(q.get("q"))}" placeholder="Cari catatan, HP, GPU…" aria-label="Cari">
      <button>Cari</button>${[...q.keys()].length ? ` <a href="/" class="nowrap">Hapus saringan</a>` : ""}
    </form>
    ${rows.length ? rows.map(r => `<a class="card" href="/r/${r.id}">
      ${r.has_shot ? `<img loading="lazy" src="/api/reports/${r.id}/screenshot" alt="">` : `<span class="noshot dim">tanpa gambar</span>`}
      <div><b>#${r.id} <span class="badge">${esc(gameName(r.game))}</span> <span class="badge ${r.kind === "crash" ? "crash" : ""}">${kindName(r.kind)}</span>
        ${esc((r.note || "(tanpa catatan)").split("\n")[0].slice(0, 140))}</b>
        <div class="dim">${esc([r.device, r.gpu, r.android && "Android " + r.android, r.app && "v" + version(r.app)].filter(Boolean).join(" · "))}</div>
        <div class="dim">${esc(when(r.received))} · <span class="badge ${r.status === "done" ? "done" : ""}">${r.status === "done" ? "Selesai" : "Terbuka"}</span></div>
      </div></a>`).join("") : `<p class="dim">Belum ada laporan${[...q.keys()].length ? " yang cocok" : ""}.</p>`}
    ${rows.length === 100 ? `<p><a href="/?${esc(more)}">Lebih lama →</a></p>` : ""}`);
}

async function reportPage(env, id) {
  const r = await get(env, id);
  if (!r)
    return page("Tidak ada", `<a href="/">← Semua laporan</a><h1>Laporan #${id} tidak ada</h1>`, 404);
  const done = r.status === "done";
  const row = (name, value) => `<tr><th>${name}</th><td>${value}</td></tr>`;
  return page(title(r), `
    <div class="top"><a href="/">← Semua laporan</a><div class="actions">
      <form method="post" action="/r/${r.id}/${done ? "open" : "done"}"><button class="primary">${done ? "Buka lagi" : "Tandai selesai"}</button></form>
      <form method="post" action="/r/${r.id}/delete" data-confirm="Hapus laporan #${r.id} beserta zip-nya? Tidak bisa dibatalkan."><button>Hapus</button></form>
    </div></div>
    <h1>${esc(title(r))}</h1>
    ${r.has_shot ? `<img class="shot" src="/api/reports/${r.id}/screenshot" alt="Screenshot laporan #${r.id}">` : `<p class="dim">Laporan ini tanpa screenshot.</p>`}
    <table class="facts">
      ${row("Waktu", esc(when(r.received)))}${row("Game", esc(gameName(r.game)))}${row("Jenis", kindName(r.kind))}${row("Versi", esc(r.app))}${row("HP", esc(r.device))}
      ${row("Android", esc(r.android))}${row("Chip", esc(r.chip))}${row("GPU", esc(r.gpu))}${row("Layar", esc(r.screen))}
      ${row("Memori", esc(r.memory))}${row("Status", done ? "Selesai" : "Terbuka")}
      ${row("Zip", `<a href="/api/reports/${r.id}/zip">${esc(r.name)}</a> <span class="dim">(${kb(r.size)})</span>`)}
    </table>
    <h2>Catatan</h2><pre>${esc(r.note || "(tanpa catatan)")}</pre>
    ${r.exits ? `<h2>Cara game terakhir berhenti</h2><pre>${esc(r.exits)}</pre>` : ""}
    ${r.log_tail ? `<h2>Akhir ${esc(r.log_name.replace("logs/", ""))}${r.log_name.endsWith(".1.log") ? ' <span class="dim">(sesi sebelumnya, yang crash)</span>' : ""}</h2>
      <pre class="log" data-end tabindex="0">${esc(r.log_tail)}</pre>` : ""}
    <h2>device.txt</h2><pre>${esc(r.device_txt)}</pre>
    <h2>Isi zip</h2><pre>${esc(r.files.map(([name, size]) => `${kb(size).padStart(9)}  ${name}`).join("\n"))}</pre>`);
}
