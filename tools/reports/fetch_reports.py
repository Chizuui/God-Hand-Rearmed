"""Download the testers' new bug reports from the report server (tools/report-server).

    python -I tools/reports/fetch_reports.py [--since ID] [--zips FOLDER] [--extract FOLDER]

Every report above the last id fetched (kept in <zips>/.last-report-id) is saved as <zips>/GHR-report-<time>.zip, the
APK's own name (with -r<id> added when another report has that name), and unzipped into <extract>/<the same name>,
with the server's view of it (id, kind, status, phone, GPU, note) in server.json there.

The admin token: GHR_REPORTS_TOKEN, else the file %USERPROFILE%\\.ghr\\report-admin-token. The server:
GHR_REPORTS_URL, else https://ghr-report.chizui.my.id.
"""
import argparse
import json
import os
import urllib.request
import zipfile
from pathlib import Path

SERVER = os.environ.get("GHR_REPORTS_URL", "https://ghr-report.chizui.my.id").rstrip("/")
TOKEN_FILE = Path.home() / ".ghr" / "report-admin-token"
MAX_UNZIPPED = 1 << 30 # the testers' zips are untrusted: one that claims more than this stays zipped


def token():
    found = os.environ.get("GHR_REPORTS_TOKEN") or (TOKEN_FILE.read_text().strip() if TOKEN_FILE.exists() else "")
    if not found:
        raise SystemExit(f"No admin token: set GHR_REPORTS_TOKEN or put it in {TOKEN_FILE}")
    return found


def get(path, auth):
    request = urllib.request.Request(SERVER + path, headers={"Authorization": "Bearer " + auth, "User-Agent": "ghr-fetch-reports"})
    with urllib.request.urlopen(request, timeout=120) as response:
        return response.read()


def save(report, data, zips, extract):
    """The zip under its APK name (a free one), then unzipped beside the others. Returns the zip's path."""
    name = report["name"]
    path = zips / name
    if path.exists() and path.read_bytes() != data:
        path = zips / f"{Path(name).stem}-r{report['id']}.zip"
    path.write_bytes(data)
    folder = extract / path.stem
    folder.mkdir(parents=True, exist_ok=True)
    try:
        with zipfile.ZipFile(path) as z:
            if sum(i.file_size for i in z.infolist()) > MAX_UNZIPPED:
                print(f"  #{report['id']}: over {MAX_UNZIPPED >> 30} GB unzipped, left zipped")
            else:
                z.extractall(folder) # zipfile drops "..", drive letters and leading slashes from member names
    except zipfile.BadZipFile as e:
        print(f"  #{report['id']}: not unzipped: {e}")
    (folder / "server.json").write_text(json.dumps(report, indent=1, ensure_ascii=False), encoding="utf-8")
    return path


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--since", type=int, help="fetch the reports above this id (default: the last one fetched)")
    parser.add_argument("--zips", type=Path, default=Path(r"E:\Project\GodHand\log"))
    parser.add_argument("--extract", type=Path, default=Path(r"D:\tmp\claude\allreports"))
    args = parser.parse_args()
    auth = token()
    args.zips.mkdir(parents=True, exist_ok=True)
    args.extract.mkdir(parents=True, exist_ok=True)
    state = args.zips / ".last-report-id"
    last = args.since if args.since is not None else int(state.read_text()) if state.exists() else 0
    count = 0
    while True:
        reports = json.loads(get(f"/api/reports?since={last}&limit=100", auth))
        if not reports:
            break
        for report in reports: # oldest first
            path = save(report, get(f"/api/reports/{report['id']}/zip", auth), args.zips, args.extract)
            note = (report["note"] or "(no note)").replace("\n", " ")[:80]
            print(f"#{report['id']} {report['kind']:5} {report['status']:4} {path.name}  {report['device']} | {report['gpu']} | {note}")
            last = report["id"]
            state.write_text(str(last))
            count += 1
    print(f"{count} new report(s); last id {last}. Zips in {args.zips}, unzipped in {args.extract}.")


if __name__ == "__main__":
    main()
