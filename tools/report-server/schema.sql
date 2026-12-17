-- The reports' D1 tables (tools/report-server). The zip is FILES/<id>.zip in R2, its screenshot FILES/<id>.jpg.
-- AUTOINCREMENT: a deleted report's id is never given again (fetch_reports.py asks for ids above the last it has).
CREATE TABLE IF NOT EXISTS reports (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  received TEXT NOT NULL,            -- server time, ISO UTC
  name TEXT NOT NULL,                -- GHR-report-<phone's local time>.zip, as the APK named it
  game TEXT NOT NULL DEFAULT 'ghr',  -- ghr | a recomp's Android package (com.ps2recomp.godhand)
  kind TEXT NOT NULL,                -- bug | crash (offered after a crash)
  status TEXT NOT NULL DEFAULT 'open', -- open | done
  app TEXT, device TEXT, android TEXT, chip TEXT, gpu TEXT, screen TEXT, memory TEXT,
  note TEXT, device_txt TEXT, files TEXT, -- files: JSON [[name, bytes], ...]
  size INTEGER NOT NULL,
  has_shot INTEGER NOT NULL DEFAULT 0,
  sender TEXT,                       -- HMAC of the uploader's address (worker.js senderOf): finds a flood from one address
  exits TEXT,                        -- exits.txt: why Android ended the game lately
  log_name TEXT, log_tail TEXT       -- the last 32 KB of the log of the session reported (kamite.1.log after a crash)
);
-- Wrong dashboard logins and refused uploads of the last day (worker.js failed()), by the same sender hash.
CREATE TABLE IF NOT EXISTS failures (at INTEGER NOT NULL, sender TEXT NOT NULL, what TEXT NOT NULL); -- what: login | upload
