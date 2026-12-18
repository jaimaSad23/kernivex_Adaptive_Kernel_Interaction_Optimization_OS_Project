"""Read-only local KERNIVEX dashboard. Serves only curated analysis summaries."""
import argparse
import json
from pathlib import Path

from flask import Flask, abort, jsonify, send_from_directory

ROOT = Path(__file__).resolve().parents[1]
RESULTS = ROOT / "results" / "curated"
STATIC = Path(__file__).resolve().parent / "static"
MAX_BYTES = 16 * 1024 * 1024

def read_summary(root, name):
    if not name or name in (".", "..") or "/" in name or "\\" in name:
        raise ValueError("Invalid result name")
    root = root.resolve()
    folder = root / name
    path = folder / "summary.json"
    if folder.is_symlink() or path.is_symlink() or path.resolve().parent.parent != root:
        raise ValueError("Result outside curated folder")
    if not path.is_file() or path.stat().st_size > MAX_BYTES:
        raise ValueError("Missing or oversized summary")
    data = json.loads(path.read_text(encoding="utf-8-sig"))
    if data.get("schema") != "kernivex.analysis.v1":
        raise ValueError("Unsupported analysis schema")
    if not isinstance(data.get("groups"), list) or not isinstance(data.get("paired_p99"), list):
        raise ValueError("Malformed analysis")
    return data

def create_app(root=RESULTS):
    app = Flask(__name__, static_folder=str(STATIC), static_url_path="/static")

    @app.after_request
    def secure(response):
        response.headers["Cache-Control"] = "no-store"
        response.headers["X-Content-Type-Options"] = "nosniff"
        response.headers["Content-Security-Policy"] = "default-src 'self'; script-src 'self'; style-src 'self'; img-src 'self' data:; connect-src 'self'; frame-ancestors 'none'"
        return response

    @app.get("/")
    def index():
        return send_from_directory(STATIC, "index.html")

    @app.get("/api/results")
    def available():
        entries = []
        if root.is_dir():
            for folder in sorted(root.iterdir(), reverse=True):
                if not folder.is_dir():
                    continue
                try:
                    data = read_summary(root, folder.name)
                except (OSError, ValueError, TypeError):
                    continue
                entries.append(dict(name=folder.name, profile=data.get("profile"), accepted=data.get("accepted"),
                                    expected=data.get("expected"), complete=data.get("complete")))
        return jsonify(entries)

    @app.get("/api/results/<name>")
    def result(name):
        try:
            return jsonify(read_summary(root, name))
        except (OSError, ValueError, TypeError):
            abort(404)

    return app

if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", type=int, default=5000)
    args = parser.parse_args()
    if not 1 <= args.port <= 65535:
        parser.error("port must be 1..65535")
    create_app().run(host="127.0.0.1", port=args.port, debug=False, use_reloader=False)
