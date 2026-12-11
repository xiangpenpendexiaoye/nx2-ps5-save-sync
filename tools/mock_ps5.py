#!/usr/bin/env python3
"""A stand-in for Garlic SaveMgr, for testing PS5 SaveSync without a PS5.

It implements the same HTTP API on port 8082 and serves saves from a plain
directory tree, so the console app can be exercised (discovery, save listing,
download, upload) against a PC:

    SAVE_ROOT/PPSA13198/sdimg_sce_bu_StellarBladeSave00/ue4savegame.dpx.sav
    SAVE_ROOT/PPSA13198/sdimg_sce_bu_StellarBladeSetting/ue4savegame.dpx.sav

Usage:
    python3 tools/mock_ps5.py --root ./mock-saves --port 8082
    python3 tools/mock_ps5.py --root ./mock-saves --title PPSA13198 \
        --seed "sdimg_sce_bu_StellarBladeSave00=/path/ps5/ue4savegame.dpx.sav"

Endpoints: /api/status /api/saves /api/mount /api/files /api/download_file
           /api/upload_file /api/unmount
"""
import argparse
import json
import shutil
import sys
import threading
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, unquote, urlparse

STATE = {"mounted": None, "root": None, "saves": []}
LOCK = threading.Lock()


def scan_saves(root: Path):
    """Every directory with files below <root>/<title id>/ is one save."""
    saves = []
    for title_dir in sorted(root.glob("*")):
        if not title_dir.is_dir():
            continue
        for save_dir in sorted(title_dir.glob("*")):
            if save_dir.is_dir():
                saves.append((title_dir.name, save_dir.name))
    return saves


def file_listing(base: Path):
    files = []
    for path in sorted(base.rglob("*")):
        relative = path.relative_to(base).as_posix()
        if path.is_dir():
            files.append({"name": relative, "dir": True, "size": 0})
        else:
            files.append({"name": relative, "dir": False, "size": path.stat().st_size})
    return files


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    server_version = "MockGarlic/1.0"

    def log_message(self, fmt, *args):  # quieter log
        sys.stderr.write("  %s\n" % (fmt % args))

    def send_json(self, payload, status=200):
        body = json.dumps(payload).encode()
        self.send_response(status)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Access-Control-Allow-Origin", "*")
        self.send_header("Connection", "close")
        self.end_headers()
        self.wfile.write(body)

    def send_file(self, path: Path):
        try:
            size = path.stat().st_size
            handle = path.open("rb")
        except OSError:
            self.send_json({"error": "not found"}, 404)
            return
        with handle:
            self.send_response(200)
            self.send_header("Content-Type", "application/octet-stream")
            self.send_header("Content-Length", str(size))
            self.send_header("Connection", "close")
            self.end_headers()
            shutil.copyfileobj(handle, self.wfile, 1024 * 256)

    def do_GET(self):
        parsed = urlparse(self.path)
        query = parse_qs(parsed.query)
        root = STATE["root"]

        if parsed.path == "/api/status":
            self.send_json({"mounted": STATE["mounted"] is not None,
                            "mount_point": "/mock/mnt",
                            "save_path": STATE["mounted"] or ""})
            return

        if parsed.path == "/api/saves":
            items = []
            for index, (title_id, save_name) in enumerate(STATE["saves"]):
                items.append({"title_id": title_id, "save_name": save_name,
                              "path": f"/mock/{title_id}/{save_name}",
                              "dir": save_name, "title_name": "",
                              "type": "ps5", "backup": False, "usb": False,
                              "uid": "1000000", "index": index})
            self.send_json({"saves": items})
            return

        if parsed.path == "/api/mount":
            index = int(query.get("idx", ["-1"])[0])
            if not 0 <= index < len(STATE["saves"]):
                self.send_json({"error": "Invalid index"})
                return
            title_id, save_name = STATE["saves"][index]
            STATE["mounted"] = root / title_id / save_name
            self.send_json({"ok": True})
            return

        if parsed.path == "/api/files":
            if STATE["mounted"] is None:
                self.send_json({"files": []})
            else:
                self.send_json({"files": file_listing(STATE["mounted"])})
            return

        if parsed.path == "/api/icon":
            if STATE["mounted"] is None:
                self.send_json({"error": "No mount"}, 404)
                return
            icon = STATE["mounted"] / "sce_sys" / "icon0.png"
            if not icon.is_file():
                self.send_json({"error": "No icon"}, 404)
                return
            self.send_file(icon)
            return

        if parsed.path == "/api/users":
            # One account per directory name found under the root.
            self.send_json({"users": [{"id": "1000000", "name": "PS5 User"}]})
            return

        if parsed.path == "/api/download_file":
            if STATE["mounted"] is None:
                self.send_json({"error": "No save mounted"})
                return
            name = unquote(query.get("name", [""])[0])
            target = STATE["mounted"] / name
            if not target.is_file() or STATE["mounted"] not in target.resolve().parents:
                self.send_json({"error": "not found"}, 404)
                return
            self.send_file(target)
            return

        if parsed.path == "/api/unmount":
            STATE["mounted"] = None
            self.send_json({"ok": True})
            return

        self.send_json({"error": "unknown endpoint"}, 404)

    def do_POST(self):
        parsed = urlparse(self.path)
        query = parse_qs(parsed.query)

        if parsed.path != "/api/upload_file":
            self.send_json({"error": "unknown endpoint"}, 404)
            return
        if STATE["mounted"] is None:
            self.send_json({"error": "No save mounted"})
            return

        name = unquote(query.get("name", [""])[0])
        if not name or ".." in name.split("/"):
            self.send_json({"error": "bad name"})
            return

        length = int(self.headers.get("Content-Length", "0"))
        target = STATE["mounted"] / name
        target.parent.mkdir(parents=True, exist_ok=True)
        remaining = length
        with target.open("wb") as out:
            while remaining > 0:
                chunk = self.rfile.read(min(remaining, 1024 * 256))
                if not chunk:
                    break
                out.write(chunk)
                remaining -= len(chunk)
        written = target.stat().st_size
        if remaining != 0:
            self.send_json({"error": "short body", "ok": False})
            return
        sys.stderr.write("  uploaded %s (%d bytes)\n" % (name, written))
        self.send_json({"ok": True, "size": written})


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--root", required=True, help="directory that holds <title>/<save>/...")
    parser.add_argument("--port", type=int, default=8082)
    parser.add_argument("--host", default="0.0.0.0")
    parser.add_argument("--seed", action="append", default=[],
                        help="copy NAME=SOURCE into the first save as NAME")
    parser.add_argument("--title", default="PPSA13198")
    arguments = parser.parse_args()

    root = Path(arguments.root).resolve()
    if not root.is_dir():
        sys.exit("root does not exist: %s" % root)

    if arguments.seed:
        save_dir = root / arguments.title / "sdimg_sce_bu_StellarBladeSave00"
        save_dir.mkdir(parents=True, exist_ok=True)
        for item in arguments.seed:
            name, _, source = item.partition("=")
            shutil.copyfile(source, save_dir / name)
            print("seeded %s" % (save_dir / name))

    STATE["root"] = root
    STATE["saves"] = scan_saves(root)
    if not STATE["saves"]:
        sys.exit("no saves found below %s (want <root>/<title id>/<save name>/files)" % root)

    print("mock Garlic SaveMgr on http://%s:%d" % (arguments.host, arguments.port))
    for index, (title_id, save_name) in enumerate(STATE["saves"]):
        print("  [%d] %s / %s" % (index, title_id, save_name))

    server = ThreadingHTTPServer((arguments.host, arguments.port), Handler)
    server.daemon_threads = True
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        print("\nstopped")


if __name__ == "__main__":
    main()
