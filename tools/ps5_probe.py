"""Read-only Garlic SaveMgr client used to inspect a PS5 save off-console.

    python tools/ps5_probe.py saves --title PPSA16388
    python tools/ps5_probe.py files 152
    python tools/ps5_probe.py pull 152 index.save out/index.save

Mount/unmount wrap every call; nothing is ever uploaded.
"""
import argparse
import json
import os
import urllib.parse
import urllib.request

HOST = "http://192.168.1.111:8082"


def api(path, timeout=60):
    with urllib.request.urlopen(HOST + path, timeout=timeout) as response:
        return response.read()


def api_json(path, timeout=60):
    return json.loads(api(path, timeout).decode("utf-8", "replace"))


def unmount():
    try:
        api("/api/unmount")
    except Exception:  # noqa: BLE001 - unmount is best effort
        pass


def main():
    global HOST

    parser = argparse.ArgumentParser()
    parser.add_argument("command", choices=["saves", "files", "pull"])
    parser.add_argument("args", nargs="*")
    parser.add_argument("--title", default="")
    parser.add_argument("--host", default=HOST)
    parsed = parser.parse_args()
    HOST = parsed.host

    if parsed.command == "saves":
        for index, save in enumerate(api_json("/api/saves")["saves"]):
            if parsed.title and save.get("title_id") != parsed.title:
                continue
            print(f"{index}\t{save.get('save_name')}\t{save.get('title_name')}\t"
                  f"backup={save.get('backup')} usb={save.get('usb')}")
        return

    index = int(parsed.args[0])
    if parsed.command == "files":
        try:
            api_json(f"/api/mount?idx={index}")
            for item in api_json("/api/files").get("files", []):
                print(f"{item.get('name')}\tdir={item.get('dir')}\t{item.get('size')}")
        finally:
            unmount()
        return

    name, out = parsed.args[1], parsed.args[2]
    try:
        api_json(f"/api/mount?idx={index}")
        data = api("/api/download_file?name=" + urllib.parse.quote(name), timeout=300)
    finally:
        unmount()
    os.makedirs(os.path.dirname(out) or ".", exist_ok=True)
    with open(out, "wb") as handle:
        handle.write(data)
    print(f"{name} -> {out} ({len(data)} bytes) head={data[:16].hex()}")


if __name__ == "__main__":
    main()
