"""FTP helper for the Switch 2, used to diagnose a failed sync.

    python tools/fetch_ns2.py tree /ps5savesync/backup
    python tools/fetch_ns2.py get /config/ps5savesync/ps5savesync.log
    python tools/fetch_ns2.py put ps5savesync.nro /switch/ps5savesync.nro

`tree` and `get` only read. `put` writes to the console and is meant for
installing a build or a hand-made profile, nothing else.
"""
import argparse
import ftplib
import os
import sys

DEFAULT_OUT = os.path.join(os.path.expanduser("~"), "Desktop", "_ns2dump")


def connect(host, port):
    ftp = ftplib.FTP()
    ftp.connect(host, port, timeout=30)
    ftp.login("", "")
    return ftp


def entries(ftp, path):
    try:
        return [(name, facts) for name, facts in ftp.mlsd(path)]
    except ftplib.error_perm:
        listing = []
        for name in ftp.nlst(path):
            base = name.rsplit("/", 1)[-1]
            listing.append((base, {"type": "file"}))
        return listing


def tree(ftp, path, depth, prefix=""):
    try:
        items = entries(ftp, path)
    except Exception as error:  # noqa: BLE001 - the console answers with odd codes
        print(f"{prefix}{path}: ERR {error}", file=sys.stderr)
        return
    for name, facts in sorted(items):
        if name in (".", "..", path):
            continue
        kind = facts.get("type", "file")
        if kind == "cdir":
            continue
        full = path.rstrip("/") + "/" + name
        if kind == "dir":
            print(f"{prefix}{full}/")
            if depth > 1:
                tree(ftp, full, depth - 1, prefix)
        else:
            print(f"{prefix}{full}  {facts.get('size', '?')}")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--host", default="192.168.1.110")
    parser.add_argument("--port", type=int, default=1337)
    parser.add_argument("--out", default=DEFAULT_OUT)
    parser.add_argument("command", choices=["tree", "get", "put"])
    parser.add_argument("paths", nargs="+")
    parser.add_argument("--depth", type=int, default=3)
    args = parser.parse_args()

    ftp = connect(args.host, args.port)
    if args.command == "tree":
        for path in args.paths:
            tree(ftp, path, args.depth)
    elif args.command == "get":
        os.makedirs(args.out, exist_ok=True)
        for path in args.paths:
            local = os.path.join(args.out, os.path.basename(path) or "download")
            with open(local, "wb") as handle:
                ftp.retrbinary("RETR " + path, handle.write)
            print(f"{path} -> {local} ({os.path.getsize(local)} bytes)")
    else:
        # put <local> <remote>
        local, remote = args.paths[0], args.paths[1]
        with open(local, "rb") as handle:
            ftp.storbinary("STOR " + remote, handle)
        print(f"{local} -> {remote} ({os.path.getsize(local)} bytes)")
    ftp.quit()


if __name__ == "__main__":
    main()
