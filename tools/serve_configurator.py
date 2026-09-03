"""Serve OneKey Studio on localhost using only the Python standard library."""

from __future__ import annotations

import argparse
import functools
import http.server
import pathlib
import socketserver
import webbrowser

HOST = "127.0.0.1"
DEFAULT_PORT = 8765
WEB_ROOT = pathlib.Path(__file__).resolve().parents[1] / "web"


class NoCacheHandler(http.server.SimpleHTTPRequestHandler):
    def end_headers(self) -> None:
        self.send_header("Cache-Control", "no-store")
        self.send_header("X-Content-Type-Options", "nosniff")
        super().end_headers()


class LocalServer(socketserver.ThreadingTCPServer):
    allow_reuse_address = True


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="Serve OneKey Studio on localhost")
    parser.add_argument("--port", type=int, default=DEFAULT_PORT)
    parser.add_argument("--no-open", action="store_true", help="do not open a browser")
    return parser.parse_args()


def main() -> None:
    args = parse_args()
    handler = functools.partial(NoCacheHandler, directory=str(WEB_ROOT))
    with LocalServer((HOST, args.port), handler) as server:
        server.daemon_threads = True
        url = f"http://{HOST}:{args.port}/"
        print(f"OneKey Studio: {url}")
        print("Press Ctrl+C to stop the local server.")
        if not args.no_open:
            webbrowser.open(url)
        try:
            server.serve_forever()
        except KeyboardInterrupt:
            print("\nOneKey Studio stopped.")


if __name__ == "__main__":
    main()
