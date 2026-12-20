"""Local KERNIVEX dashboard: curated results (read only) plus whitelisted one-at-a-time experiment runs."""
import argparse
import json
import re
from pathlib import Path

from flask import Flask, abort, jsonify, request, send_from_directory

from runner import RequestError, RunManager

ROOT = Path(__file__).resolve().parents[1]
RESULTS = ROOT / "results" / "curated"
STATIC = Path(__file__).resolve().parent / "static"
MAX_BYTES = 16 * 1024 * 1024

SEGMENT = re.compile(r"^[A-Za-z0-9][A-Za-z0-9._-]{0,127}$")
ANALYSIS_SCHEMA = "kernivex.analysis.v1"
DEMO_SCHEMA = "kernivex.demo_comparison.v1"

def safe_file(root, name, leaf):
    """Resolve <root>/<one or two safe segments>/<leaf> without following links; raise ValueError otherwise."""
    if not isinstance(name, str):
        raise ValueError("Invalid result name")
    parts = name.split("/")
    if not 1 <= len(parts) <= 2 or not all(SEGMENT.match(part) for part in parts):
        raise ValueError("Invalid result name")
    root = root.resolve()
    folder = root.joinpath(*parts)
    check = root
    for part in parts:
        check = check / part
        if check.is_symlink():
            raise ValueError("Result outside curated folder")
    path = folder / leaf
    if path.is_symlink() or path.resolve().parent != folder.resolve() or root not in folder.resolve().parents:
        raise ValueError("Result outside curated folder")
    if not path.is_file() or path.stat().st_size > MAX_BYTES:
        raise ValueError("Missing or oversized file")
    return path

def read_summary(root, name):
    data = json.loads(safe_file(root, name, "summary.json").read_text(encoding="utf-8-sig"))
    if data.get("schema") != ANALYSIS_SCHEMA:
        raise ValueError("Unsupported analysis schema")
    if not isinstance(data.get("groups"), list) or not isinstance(data.get("paired_p99"), list):
        raise ValueError("Malformed analysis")
    return data

def read_demo(root, name):
    data = json.loads(safe_file(root, name, "summary.json").read_text(encoding="utf-8-sig"))
    if data.get("schema") != DEMO_SCHEMA:
        raise ValueError("Unsupported demo schema")
    if not isinstance(data.get("variants"), dict) or not isinstance(data.get("comparisons"), list):
        raise ValueError("Malformed demo comparison")
    return data

def candidate_names(root):
    """Folders that may hold a summary.json: curated/<name> and curated/<group>/<name> (Stage D2 layout)."""
    if not root.is_dir():
        return
    for folder in sorted(root.iterdir(), reverse=True):
        if folder.is_symlink() or not folder.is_dir() or not SEGMENT.match(folder.name):
            continue
        yield folder.name
        for sub in sorted(folder.iterdir()):
            if sub.is_dir() and not sub.is_symlink() and SEGMENT.match(sub.name):
                yield folder.name + "/" + sub.name

def read_evidence(root, name, schema):
    """Read one known evidence file from <curated>/evidence. Returns None when it is absent, a link or invalid."""
    path = root / "evidence" / name
    try:
        if path.parent.is_symlink() or path.is_symlink() or not path.is_file() or path.stat().st_size > MAX_BYTES:
            return None
        data = json.loads(path.read_text(encoding="utf-8-sig"))
    except (OSError, ValueError):
        return None
    return data if isinstance(data, dict) and data.get("schema") == schema else None

def pick(source, keys):
    """Copy only the named plain values (text, numbers, booleans, null)."""
    if not isinstance(source, dict):
        return {}
    return {k: source[k] for k in keys if k in source and (source[k] is None or isinstance(source[k], (str, int, float, bool)))}

def platform_info(root):
    """Safe, display-only facts. Process ids, thread ids and any machine or user names are never forwarded."""
    caps = read_evidence(root, "M01_capabilities.json", "kernivex.capabilities.v1")
    etw = read_evidence(root, "M19-etw-report.json", "kernivex.etw.v1")
    out = {"capabilities": None, "etw": None}
    if caps:
        probes = [pick(p, ("id", "title", "optional", "status")) for p in caps.get("probes", []) if isinstance(p, dict)]
        out["capabilities"] = {"system": pick(caps.get("system", {}), ("windows_build", "windows_display_version", "processor_architecture",
                                              "logical_processors", "total_physical_memory_bytes", "elevated")),
                               "summary": pick(caps.get("summary", {}), ("core_total", "core_supported", "core_all_supported", "ioring_optional_status")),
                               "probes": probes}
    if etw:
        out["etw"] = pick(etw, ("status", "stage", "win32_code", "scope", "events_lost", "log_buffers_lost", "nt_syscalls", "context_switches_in"))
    return out

LOCAL_HOSTS = ("127.0.0.1", "localhost")

def create_app(root=RESULTS, runs=None):
    app = Flask(__name__, static_folder=str(STATIC), static_url_path="/static")
    app.config["MAX_CONTENT_LENGTH"] = 4096
    runs = runs if runs is not None else RunManager()

    @app.before_request
    def local_only():
        # Guards against DNS rebinding and cross-site requests: the page must be opened by a local name,
        # and a browser on another site cannot add the custom header below without our permission (no CORS).
        if request.host.rsplit(":", 1)[0].strip("[]") not in LOCAL_HOSTS:
            abort(403)
        if request.method == "POST" and request.endpoint is not None:
            if request.headers.get("X-Kernivex-Request") != "1" or not request.is_json:
                abort(403)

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
        for name in candidate_names(root):
            try:
                data = read_summary(root, name)
            except (OSError, ValueError, TypeError):
                continue
            group, _, leaf = name.partition("/")
            entries.append(dict(name=name, group=group, leaf=leaf or None, profile=data.get("profile"), accepted=data.get("accepted"),
                                expected=data.get("expected"), complete=data.get("complete")))
        return jsonify(entries)

    @app.get("/api/results/<path:name>")
    def result(name):
        try:
            return jsonify(read_summary(root, name))
        except (OSError, ValueError, TypeError):
            abort(404)

    @app.get("/api/demos")
    def demos():
        entries = []
        for name in candidate_names(root):
            try:
                data = read_demo(root, name)
            except (OSError, ValueError, TypeError):
                continue
            entries.append(dict(name=name, group=name.partition("/")[0], variants=len(data["variants"]), seeds=data.get("seeds")))
        return jsonify(entries)

    @app.get("/api/demos/<path:name>")
    def demo(name):
        try:
            return jsonify(read_demo(root, name))
        except (OSError, ValueError, TypeError):
            abort(404)

    @app.get("/api/platform")
    def platform():
        return jsonify(platform_info(root))

    @app.get("/api/run")
    def run_status():
        return jsonify(runs.snapshot())

    @app.post("/api/run")
    def run_start():
        body = request.get_json(silent=True)
        try:
            return jsonify(runs.start(body)), 202
        except RequestError as exc:
            return jsonify(error=str(exc)), 400
        except FileNotFoundError as exc:
            return jsonify(error=str(exc)), 503
        except RuntimeError as exc:
            return jsonify(error=str(exc)), 409

    @app.post("/api/run/cancel")
    def run_cancel():
        return jsonify(cancelled=runs.cancel())

    return app

if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", type=int, default=5000)
    args = parser.parse_args()
    if not 1 <= args.port <= 65535:
        parser.error("port must be 1..65535")
    create_app().run(host="127.0.0.1", port=args.port, debug=False, use_reloader=False)
