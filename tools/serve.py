"""Serves the web build locally: python tools/serve.py [--preset web-release] [--port 8080]"""

import argparse
import functools
import http.server
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent


class Handler(http.server.SimpleHTTPRequestHandler):
    extensions_map = {
        **http.server.SimpleHTTPRequestHandler.extensions_map,
        ".wasm": "application/wasm",
        ".js": "text/javascript",
    }

    def end_headers(self):
        self.send_header("Cache-Control", "no-store")
        # Cross-origin isolation: needed for SharedArrayBuffer once we use
        # multithreaded Qt/Emscripten builds; harmless for single-threaded ones.
        self.send_header("Cross-Origin-Opener-Policy", "same-origin")
        self.send_header("Cross-Origin-Embedder-Policy", "require-corp")
        super().end_headers()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--preset", default="web-release", help="CMake preset whose output to serve")
    parser.add_argument("--port", type=int, default=8080)
    parser.add_argument("--bind", default="127.0.0.1")
    args = parser.parse_args()

    root = REPO_ROOT / "build" / args.preset / "bin"
    if not (root / "index.html").is_file():
        raise SystemExit(f"{root / 'index.html'} not found. Build first: tools/build-web.ps1 -Preset {args.preset}")

    handler = functools.partial(Handler, directory=str(root))
    with http.server.ThreadingHTTPServer((args.bind, args.port), handler) as server:
        print(f"Serving {root}")
        print(f"Open http://{args.bind}:{args.port}/")
        try:
            server.serve_forever()
        except KeyboardInterrupt:
            pass


if __name__ == "__main__":
    main()
