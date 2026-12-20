"""Whitelisted, one-at-a-time experiment runner for the local dashboard (FR-20).

The browser sends a small JSON request. Every field is validated against a fixed whitelist and turned
into an argument list for kernivex_bench.exe or kernivex_demo.exe in this project's build folder.
No shell is used, no path, file name or free text from the browser reaches the command line, and only
one run can be active at a time.
"""
import json
import subprocess
import threading
import time
from collections import deque
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MODES = ("static", "fixed", "queue-adaptive", "drab", "threshold-migration", "camo", "independent", "jaco", "predictive", "jaco-x")
MODEL_MODES = {"camo", "independent", "jaco", "predictive", "jaco-x"}
TRANSPORTS = ("pipe", "socket", "shm")
WORKLOADS = ("steady", "bursty", "mixed", "alternating", "deadline", "slow-consumer")
CONTENTION = ("none", "cpu", "memory")
ABLATIONS = ("none", "no-depth", "no-notify", "no-uncertainty", "no-prediction", "no-migration", "no-hysteresis")
INTEGERS = {  # name -> (lowest, highest, default); the same limits the native programs enforce, tightened for the UI
    "messages": (1000, 200000, 20000), "size": (1, 16344, 256), "seed": (0, 1000000, 1),
    "batch": (1, 128, 16), "max_wait_us": (0, 100000, 500), "lines": (1000, 200000, 20000)}
CHOICES = {"mode": MODES, "transport": TRANSPORTS, "workload": WORKLOADS, "contention": CONTENTION, "ablation": ABLATIONS}
TIMEOUT_S = 300
HISTORY = 10

class RequestError(ValueError):
    pass

def parse_request(body):
    """Validate the browser request and return (kind, clean_fields). Raises RequestError."""
    if not isinstance(body, dict):
        raise RequestError("request must be a JSON object")
    kind = body.get("kind", "bench")
    if kind not in ("bench", "demo"):
        raise RequestError("kind must be bench or demo")
    allowed = set(CHOICES) | set(INTEGERS) | {"kind"}
    if kind == "bench":
        allowed.discard("lines")
    else:
        allowed -= {"messages", "workload", "size"}
    unknown = set(body) - allowed
    if unknown:
        raise RequestError("unknown or unsupported field: " + ", ".join(sorted(unknown)))
    clean = {}
    for name, values in CHOICES.items():
        if name in allowed:
            value = body.get(name, "static" if name == "mode" else "pipe" if name == "transport" else "steady" if name == "workload" else "none")
            if not isinstance(value, str) or value not in values:
                raise RequestError(f"{name} must be one of: {', '.join(values)}")
            clean[name] = value
    if clean.get("ablation", "none") != "none" and clean.get("mode") != "jaco-x":
        raise RequestError("an ablation can only be used with the jaco-x policy")
    if clean.get("ablation") == "no-depth":
        raise RequestError("the no-depth ablation needs file input, which the dashboard does not offer")
    for name, (low, high, default) in INTEGERS.items():
        if name in allowed:
            value = body.get(name, default)
            if isinstance(value, bool) or not isinstance(value, int) or not low <= value <= high:
                raise RequestError(f"{name} must be a whole number from {low} to {high}")
            clean[name] = value
    return kind, clean

def build_command(kind, fields, exe, calibration):
    cmd = [str(exe)]
    pairs = [("mode", "--mode"), ("transport", "--transport"), ("workload", "--workload"), ("size", "--size"),
             ("messages", "--messages"), ("lines", "--generate-lines"), ("seed", "--seed"),
             ("contention", "--contention"), ("ablation", "--ablation")]
    for key, flag in pairs:
        if key in fields:
            if key == "ablation" and fields[key] == "none":
                continue  # "none" means: do not ablate. The native programs only accept --ablation together with jaco-x.
            cmd += [flag, str(fields[key])]
    if fields["mode"] != "static":
        # The native programs accept a waiting time only for fixed, drab and the migrating policies;
        # queue-adaptive batching has no timer, so its waiting time must be 0.
        wait = 0 if fields["mode"] == "queue-adaptive" else fields["max_wait_us"]
        cmd += ["--batch", str(fields["batch"]), "--max-wait-us", str(wait)]
    if fields["mode"] in MODEL_MODES:
        cmd += ["--calibration", str(calibration)]
    cmd += ["--json", "--timeout-s", str(TIMEOUT_S)]
    return cmd

def _numbers(source, keys):
    return {k: source[k] for k in keys if isinstance(source.get(k), (int, float)) and not isinstance(source.get(k), bool)}

def _ratio(part, whole):
    return part / whole if isinstance(part, (int, float)) and isinstance(whole, (int, float)) and whole else None

def _text(value, limit=16):
    return value if isinstance(value, str) and 0 < len(value) <= limit and value.isascii() else None

def summarize_output(kind, text):
    """Small, display-only summary of the native JSON (numbers and short strings only)."""
    r = json.loads(text)
    out = {"status": r.get("status")}
    controller, migration = r.get("controller", {}), r.get("migration", {})
    if kind == "bench":
        out.update(_numbers(r.get("latency_us", {}), ("p50", "p95", "p99", "max")))
        out.update(_numbers(r, ("throughput_msgs_per_s", "elapsed_s")))
        received = r.get("integrity", {}).get("received")
        counts = r.get("counts", {})
        out["messages"] = received
        out["integrity_ok"] = bool(r.get("integrity", {}).get("checksum_ok"))
        out.update({"submissions": counts.get("submissions"), "win32_calls": counts.get("win32_calls")})
        out["submissions_per_msg"] = _ratio(counts.get("submissions"), received)
        out["notifications_per_msg"] = _ratio(counts.get("notifications"), received)
        out["win32_calls_per_msg"] = _ratio(counts.get("win32_calls"), received)
        cpu = r.get("cpu_ms", {})
        out["cpu_ms"] = sum(v for v in (cpu.get("producer"), cpu.get("consumer")) if isinstance(v, (int, float))) if cpu else None
        out["buffer_peak_bytes"] = r.get("memory", {}).get("app_buffer_peak_bytes")
        out["deadline_misses"] = r.get("deadline_misses")
        out["mean_batch_messages"] = r.get("batching", {}).get("mean_batch_messages")
    else:
        out.update(_numbers(r.get("ipc_latency_us", {}), ("p50", "p95", "p99", "max")))
        out.update(_numbers(r, ("throughput_lines_per_s",)))
        out["messages"] = r.get("lines")
        out["integrity_ok"] = bool(r.get("checksum_ok")) and bool(r.get("summary_match"))
        out["elapsed_s"] = r["elapsed_ns"] / 1e9 if isinstance(r.get("elapsed_ns"), int) else None
        out["submissions"] = out["win32_calls"] = None
        out["deadline_misses"] = r.get("deadline_misses")
        out["buffer_peak_bytes"] = r.get("app_buffer_peak_bytes")
        out["mean_batch_messages"] = _ratio(r.get("lines"), r.get("batches"))
    out["migrations"] = migration.get("count")
    out["rollbacks"] = migration.get("rollbacks")
    out["migration_pause_us"] = migration.get("pause_us_total")
    out["transport_end"] = _text(migration.get("transport_end"))
    out["decisions"] = controller.get("decisions")
    out["final_batch"] = controller.get("final_batch")
    out["final_wait_us"] = controller.get("final_wait_us")
    out["controller_us"] = controller.get("overhead_us_total")
    out["deadline_guard_flushes"] = controller.get("deadline_guard_flushes")
    out["contention"] = r.get("contention", {}).get("kind")
    return {k: v for k, v in out.items() if v is None or isinstance(v, (str, int, float, bool))}

def default_launcher(command, timeout, register):
    proc = subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, encoding="utf-8", cwd=str(ROOT))
    register(proc)
    try:
        stdout, stderr = proc.communicate(timeout=timeout)
    except subprocess.TimeoutExpired:
        proc.kill()
        proc.communicate()
        return None, "", "timed out"
    return proc.returncode, stdout, stderr

class RunManager:
    def __init__(self, root=ROOT, launcher=default_launcher):
        self.root = Path(root)
        self.launcher = launcher
        self.lock = threading.Lock()
        self.state = {"state": "idle"}
        self.history = deque(maxlen=HISTORY)
        self.proc = None
        self.thread = None
        self.counter = 0

    def executable(self, kind):
        name = "kernivex_bench.exe" if kind == "bench" else "kernivex_demo.exe"
        for folder in ("build", "build-m09"):
            path = self.root / folder / name
            if path.is_file():
                return path
        return None

    def snapshot(self):
        with self.lock:
            return {**self.state, "history": list(self.history)}

    def start(self, body):
        kind, fields = parse_request(body)
        exe = self.executable(kind)
        if exe is None:
            raise FileNotFoundError("build the project first: kernivex_bench.exe or kernivex_demo.exe not found")
        calibration = self.root / "benchmarks" / "calibration" / "default.json"
        if fields["mode"] in MODEL_MODES and not calibration.is_file():
            raise FileNotFoundError("calibration file benchmarks/calibration/default.json is missing")
        command = build_command(kind, fields, exe, calibration)
        with self.lock:
            if self.state.get("state") == "running":
                raise RuntimeError("a run is already in progress")
            self.counter += 1
            self.state = {"state": "running", "id": self.counter, "kind": kind, "request": fields, "started": time.time()}
            run_id = self.counter
        self.thread = threading.Thread(target=self._work, args=(run_id, kind, fields, command), daemon=True)
        self.thread.start()
        return self.snapshot()

    def _register(self, proc):
        self.proc = proc

    def _work(self, run_id, kind, fields, command):
        result, error, cancelled = None, None, False
        try:
            code, stdout, stderr = self.launcher(command, TIMEOUT_S + 10, self._register)
            with self.lock:
                cancelled = self.state.get("cancel_requested", False)
            if cancelled:
                error = "cancelled"
            elif code is None:
                error = "run timed out"
            elif code != 0:
                error = f"native program exited with code {code}: {(stderr or stdout).strip()[:300]}"
            else:
                result = summarize_output(kind, stdout)
                if not result.get("integrity_ok"):
                    error, result = "integrity check failed", None
        except (OSError, ValueError, KeyError, TypeError) as exc:
            error = f"run failed: {exc}"
        with self.lock:
            final = {**self.state, "state": "cancelled" if cancelled else "failed" if error else "done",
                     "finished": time.time(), "error": error, "result": result}
            final.pop("cancel_requested", None)
            self.state = final
            self.history.appendleft({k: final[k] for k in ("id", "kind", "request", "state", "error", "result")})
        self.proc = None

    def cancel(self):
        with self.lock:
            if self.state.get("state") != "running":
                return False
            self.state["cancel_requested"] = True
        proc = self.proc
        if proc is not None:
            try:
                proc.kill()
            except OSError:
                pass
        return True
