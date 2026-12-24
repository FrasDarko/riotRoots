"""Read-only ATLAS build monitor. Only named build logs supply task counters."""
import argparse
import getpass
import hmac
import ipaddress
import json
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import os
from pathlib import Path
import re
import secrets
import time

root = Path(__file__).resolve().parents[2] / "build/atlas"
status = root / "progress.json"
stages = ["Inventory & baseline", "Core & snapshots", "Dear ImGui", "Commands & recovery",
          "SOKRAT", "Aether", "Decision trace", "World inspector", "Profiler & recorder",
          "Stress & A/B", "Validation", "System adapters"]
states = ("running", "passed", "limited", "failed")


def update(args):
    root.mkdir(exist_ok=True, parents=True)
    data = json.loads(status.read_text()) if status.exists() else {
        "start": time.time(), "current": 0, "steps": [{"name": s, "state": "queued"} for s in stages]}
    if args.phase is not None:
        data["steps"][args.phase].update(state=args.state, note=args.note, changed=time.time())
        data["current"] = args.phase
    if args.track is not None:
        data["tracks"] = args.track
    tmp = status.with_suffix(".tmp")
    tmp.write_text(json.dumps(data))
    tmp.replace(status)


def counter(name):
    if not re.fullmatch(r"[a-z0-9-]+", name):
        return None
    try:
        with (root / (name + ".log")).open("rb") as stream:
            stamp = os.fstat(stream.fileno()).st_mtime
            stream.seek(max(0, stream.seek(0, 2) - 32768))
            tail = stream.read().decode(errors="replace")
    except FileNotFoundError:
        return None
    hits = re.findall(r"(?:\[|^\s*)(\d+)\s*/\s*(\d+)(?:\]| Test)\s*(.*)", tail, re.M)
    line = hits[-1] if hits else ("0", "0", "")
    # Return progress and a short target name, never the command line, paths or raw log.
    label = re.search(r"(?:^|[ /])([\w.:-]+)(?:\s*\.{2,}.*)?$", line[2])
    error = bool(re.search(r"^FAILED:|tests failed out of|^ninja: build stopped", tail, re.M)
                 and "100% tests passed" not in tail)
    exit_status = re.search(r"Build exit code (-?\d+)\s*$", tail)
    if exit_status:
        error = int(exit_status[1]) != 0
    return dict(name=name, done=int(line[0]), total=int(line[1]), changed=stamp, finished=bool(exit_status),
                label=label[1][:80] if label else "", error=error)


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def do_GET(self):
        if self.headers.get("Host") != host or self.headers.get("Origin", origin) != origin:
            return self.send_error(403)
        if self.path == "/":
            content, mime = page, "text/html"
        elif self.path == "/status":
            if not hmac.compare_digest(self.headers.get("Authorization", "").encode(), bearer):
                return self.send_error(403)
            data = json.loads(status.read_text())
            data["tracks"] = list(filter(None, map(counter, data.get("tracks", []))))
            data["now"] = time.time()
            if args.runtime:
                live = root.parents[1] / "atlas-captures/live.json"
                try:
                    if time.time() - live.stat().st_mtime < 2:
                        metrics = json.loads(live.read_text())
                        keys = ("world", "frame", "tick", "work_ms", "draws", "active", "dropped")
                        data["runtime"] = {key: float(metrics[key]) for key in keys}
                except (OSError, ValueError, KeyError, TypeError):
                    pass
            content, mime = json.dumps(data).encode(), "application/json"
        else:
            return self.send_error(404)
        self.send_response(200)
        self.send_header("Content-Type", mime + "; charset=utf-8")
        self.send_header("Content-Length", str(len(content)))
        self.send_header("Cache-Control", "no-store")
        self.send_header("Referrer-Policy", "no-referrer")
        self.send_header("Content-Security-Policy", "default-src 'none'; script-src 'unsafe-inline'; "
                         "style-src 'unsafe-inline'; connect-src 'self'; frame-ancestors 'none'")
        self.end_headers()
        self.wfile.write(content)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bind", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=8791)
    parser.add_argument("--hours", type=int, choices=range(1, 25), default=12)
    parser.add_argument("--phase", type=int, choices=range(len(stages)))
    parser.add_argument("--state", choices=states, default="running")
    parser.add_argument("--note", default="")
    parser.add_argument("--track", nargs="*")
    parser.add_argument("--resume", action="store_true", help="Prompt for an existing loopback session key")
    parser.add_argument("--runtime", action="store_true", help="Include local in-game counters on loopback")
    args = parser.parse_args()
    if args.phase is not None or args.track is not None:
        update(args)
    else:
        address = ipaddress.IPv4Address(args.bind)
        if args.runtime and not address.is_loopback:
            parser.error("Live runtime counters are only served on loopback")
        if not address.is_private or address.is_unspecified or address.is_multicast or address.is_reserved:
            parser.error("Choose a specific private LAN or loopback address")
        if not status.exists():
            args.phase = 0
            update(args)
        page = Path(__file__).with_name("monitor.html").read_bytes()
        host = f"{address}:{args.port}"
        origin = "http://" + host
        if args.resume and not address.is_loopback:
            parser.error("Sessions may only be resumed on loopback")
        token = getpass.getpass("Previous local session key: ") if args.resume else secrets.token_urlsafe(24)
        if not re.fullmatch(r"[a-zA-Z0-9_-]{32}", token):
            parser.error("Use a key from a previous build monitor session")
        bearer = ("Bearer " + token).encode()
        with ThreadingHTTPServer((str(address), args.port), Handler) as server:
            server.timeout = 2
            end = time.monotonic() + args.hours * 3600
            print(f"{origin}/#{token}", flush=True)
            while time.monotonic() < end:
                server.handle_request()
