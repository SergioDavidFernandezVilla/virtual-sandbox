"""Measure an engine executable from the repository root using the standard library."""

import argparse
from concurrent.futures import ThreadPoolExecutor
from contextlib import contextmanager
import json
import math
from pathlib import Path
import shutil
import socket
import statistics
import subprocess
import tempfile
import threading
import time


SCENES = ("hello_sdf", "gpu_sim")
SIZE = (1280, 720)
TIMEOUT = 30
OUTPUT = Path("build/bench")
INIT = {"protocolVersion": "2024-11-05", "capabilities": {},
        "clientInfo": {"name": "vsb-benchmark", "version": "1"}}


def manifest(name):
    return Path("experiments") / name / "experiment.toml"


def stats(samples):
    ordered = sorted(samples)
    return {"n": len(ordered), "median": statistics.median(ordered),
            **{f"p{p}": ordered[math.ceil(p * len(ordered) / 100) - 1] for p in (50, 95, 99)}}


def wire(method, identifier=None, **params):
    request = {"jsonrpc": "2.0", "method": method, "params": params}
    if identifier is not None:
        request["id"] = identifier
    return json.dumps(request) + "\n"


def reply(line, identifier):
    data = json.loads(line)
    if data.get("jsonrpc") != "2.0" or data.get("id") != identifier or "error" in data:
        raise RuntimeError(f"Unexpected JSON-RPC reply: {data}")
    return data["result"]


def tool(result, expect_error=False, allow_shader_errors=False):
    data = json.loads(result["content"][0]["text"])
    if (result["isError"] != expect_error or data.get("validation_errors")
            or (not expect_error and data.get("status") == "error")
            or (not expect_error and not allow_shader_errors and data.get("shader_errors"))):
        raise RuntimeError(f"Unexpected engine result: {data}")
    return data


def run_engine(command, requests=None):
    started = time.perf_counter_ns()
    result = subprocess.run(command, input=requests, capture_output=True, text=True,
                            encoding="utf-8", timeout=TIMEOUT)
    duration_ms = (time.perf_counter_ns() - started) / 1e6
    if result.returncode or result.stderr:
        raise RuntimeError(f"Engine exit={result.returncode}: {result.stderr}")
    return result.stdout, duration_ms


def gpu_samples(command, count, warmup):
    identifiers = range(2, 2 + count + warmup)
    requests = [wire("initialize", 1, **INIT), wire("notifications/initialized")]
    requests.extend(wire("tools/call", i, name="step_and_capture", arguments={"frames": 1})
                    for i in identifiers)
    stdout, _ = run_engine([*command, "--mcp"], "".join(requests))
    lines = stdout.splitlines()
    if len(lines) != 1 + len(identifiers):
        raise RuntimeError(f"Unexpected step response count: {len(lines)}")
    reply(lines[0], 1)
    samples = [tool(reply(line, i))["gpu_ms"] for i, line in zip(identifiers, lines[1:])][warmup:]
    if not all(sample["total"] > 0 for sample in samples):
        raise RuntimeError("Missing or zero GPU timestamps")
    return samples


def benchmark_gpu(base, args):
    for name in SCENES:
        command = [*base, "--run", manifest(name).as_posix()]
        samples = gpu_samples(command, args.gpu_samples, args.warmup)
        groups = {"total_span": [sample["total"] for sample in samples]}
        for entry in samples[0]["passes"]:
            values = [item["ms"] for sample in samples for item in sample["passes"]
                      if item["name"] == entry["name"]]
            if any(values):
                groups[entry["name"]] = values

        modes = {}
        for mode in ("startup_one_frame", "startup_one_frame_png"):
            runs = []
            for index in range(args.launches):
                prefix = OUTPUT / f"{name}-{mode}-{index + 1}"
                report = prefix.with_suffix(".json")
                png = prefix.with_suffix(".png")
                extra = ["--out", png.as_posix()] if mode.endswith("png") else []
                _, elapsed = run_engine([*command, "--frames", "1", "--report", report.as_posix(), *extra])
                data = json.loads(report.read_text(encoding="utf-8"))
                if (data["status"] != "ok" or data["frames_rendered"] != 1
                        or data["resolution"] != list(SIZE) or data["validation_errors"] or data["shader_errors"]):
                    raise RuntimeError(f"Invalid single-frame report: {report}")
                if extra and not png.read_bytes().startswith(b"\x89PNG\r\n\x1a\n"):
                    raise RuntimeError(f"Invalid PNG: {png}")
                runs.append({"wall_ms": elapsed, "host_avg_frame_ms": data["avg_frame_ms"],
                             "report": report.as_posix()})
            modes[mode] = {"median_wall_ms": statistics.median(run["wall_ms"] for run in runs),
                           "median_host_avg_frame_ms": statistics.median(run["host_avg_frame_ms"] for run in runs),
                           "runs": runs}
        yield {"experiment": name, "resolution": SIZE, "warmup_frames": args.warmup,
               "gpu_ms": {key: stats(values) for key, values in groups.items()},
               "gpu_samples_ms": samples, "launches": modes}


class Client:
    def __init__(self, stream):
        self.stream = stream
        self.identifier = 0

    def request(self, method, **params):
        self.identifier += 1
        self.stream.write(wire(method, self.identifier, **params).encode())
        self.stream.flush()
        return reply(self.stream.readline(), self.identifier)

    def call(self, name, expect_error=False, allow_shader_errors=False, **arguments):
        return tool(self.request("tools/call", name=name, arguments=arguments), expect_error, allow_shader_errors)


@contextmanager
def connect(port):
    with socket.create_connection(("127.0.0.1", port), timeout=TIMEOUT) as connection:
        with connection.makefile("rwb") as stream:
            client = Client(stream)
            client.request("initialize", **INIT)
            stream.write(wire("notifications/initialized").encode())
            stream.flush()
            yield client


@contextmanager
def listener(base, port):
    with socket.socket() as probe:
        probe.bind(("127.0.0.1", port))
    with tempfile.TemporaryFile(mode="w+b") as diagnostics:
        process = subprocess.Popen([*base, "--listen", f"127.0.0.1:{port}"],
                                   stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=diagnostics)
        try:
            deadline = time.monotonic() + 10
            while process.poll() is None:
                try:
                    with socket.create_connection(("127.0.0.1", port), timeout=0.2):
                        break
                except OSError:
                    if time.monotonic() >= deadline:
                        raise RuntimeError("Listener did not start")
                    time.sleep(0.05)
            else:
                raise RuntimeError(f"Listener exited with code {process.returncode}")
            yield
            if process.poll() is not None:
                raise RuntimeError(f"Listener exited during measurement: {process.returncode}")
        finally:
            if process.poll() is None:
                process.terminate()
                process.wait(timeout=TIMEOUT)
            diagnostics.seek(0)
            if data := diagnostics.read():
                print(data.decode("utf-8", errors="replace").strip())


def reload_check(client):
    with tempfile.TemporaryDirectory(prefix="reload-", dir=OUTPUT) as folder:
        fixture = Path(folder).resolve().relative_to(Path.cwd()) / "hello_sdf"
        shutil.copytree(manifest("hello_sdf").parent, fixture)
        client.call("load_experiment", path=(fixture / "experiment.toml").as_posix())
        before = client.call("get_state")
        shader = fixture / "sdf.comp"
        original = shader.read_bytes()
        shader.write_bytes(original + b"\n#error Intentional benchmark fixture error\n")
        failed = client.call("reload_experiment", expect_error=True)
        during = client.call("get_state", allow_shader_errors=True)
        if (not failed.get("shader_errors") or not during.get("shader_errors")
                or any(during[key] != before[key] for key in ("experiment", "frame", "passes"))):
            raise RuntimeError("Failed reload did not retain the active state and diagnostics")
        shader.write_bytes(original)
        client.call("reload_experiment")
        recovered = client.call("step_and_capture", frames=1)
        return {"shader_errors": len(failed["shader_errors"]), "retained_state": True,
                "recovered_frame": recovered["frame"], "validation_errors": recovered["validation_errors"]}


def concurrency_round(port, clients, count, batch):
    ready = threading.Barrier(clients + bool(batch), timeout=TIMEOUT)
    done = threading.Event()

    def reader():
        with connect(port) as client:
            client.call("get_state")
            ready.wait()
            samples = []
            for _ in range(count):
                start = time.perf_counter_ns()
                state = client.call("get_state")
                samples.append((time.perf_counter_ns() - start) / 1e6)
                if state["experiment"] != "gpu_sim" or state["resolution"] != list(SIZE):
                    raise RuntimeError("Unexpected active experiment or render resolution")
            return samples

    def stepper():
        with connect(port) as client:
            ready.wait()
            completed = 0
            while not done.is_set():
                client.call("step_and_capture", frames=batch)
                completed += 1
            return completed

    with ThreadPoolExecutor(max_workers=clients + bool(batch)) as pool:
        readers = [pool.submit(reader) for _ in range(clients)]
        worker = pool.submit(stepper) if batch else None
        try:
            samples = [sample for reader_job in readers for sample in reader_job.result()]
        finally:
            done.set()
        batches = worker.result() if worker else 0
    return {"clients": clients, "batch_frames": batch, "batches_completed": batches,
            "rtt_ms": stats(samples), "samples_ms": samples}


def benchmark_mcp(base, args):
    with listener(base, args.port):
        with connect(args.port) as client:
            yield {"reload": reload_check(client)}
            client.call("load_experiment", path=manifest("gpu_sim").as_posix())
            client.call("step_and_capture", frames=args.warmup)
        for clients in (1, 4, 16):
            for batch in (0, args.batch):
                yield concurrency_round(args.port, clients, args.requests, batch)
        with connect(args.port) as client:
            timings = client.call("get_gpu_timings")
            yield {"validation_errors": timings["validation_errors"]}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", type=Path, required=True)
    parser.add_argument("--mode", choices=("gpu", "mcp", "editor"), required=True)
    parser.add_argument("--gpu-samples", type=int, default=300)
    parser.add_argument("--warmup", type=int)
    parser.add_argument("--repeats", type=int, default=3)
    parser.add_argument("--launches", type=int, default=5)
    parser.add_argument("--requests", type=int, default=100)
    parser.add_argument("--batch", type=int, default=20)
    parser.add_argument("--port", type=int, default=17779)
    args = parser.parse_args()
    if args.warmup is None:
        args.warmup = 120 if args.mode == "editor" else 30
    if min(args.repeats, args.gpu_samples, args.warmup, args.launches, args.requests, args.batch) < 1:
        parser.error("sample, warmup, launch, request and batch counts must be positive")
    if not 1 <= args.port <= 65535:
        parser.error("port must be between 1 and 65535")
    if args.exe.is_absolute() or not args.exe.is_file() or not manifest(SCENES[0]).is_file():
        parser.error("run from the repository root with a relative path to the executable")
    OUTPUT.mkdir(parents=True, exist_ok=True)
    if args.mode == "editor":
        from editor_benchmark import benchmark_editor
        benchmark_editor(args, OUTPUT, stats)
        return
    command = [args.exe.as_posix(), "--headless", "--quiet", "--no-hot-reload",
               "--width", str(SIZE[0]), "--height", str(SIZE[1])]
    measure = benchmark_gpu if args.mode == "gpu" else benchmark_mcp
    output = OUTPUT / f"{args.mode}.json"
    results = {"status": "running", "mode": args.mode, "engine": command, "results": []}
    try:
        for result in measure(command, args):
            results["results"].append(result)
            summary = {key: value for key, value in result.items() if key not in ("samples_ms", "gpu_samples_ms")}
            print(json.dumps(summary), flush=True)
        results["status"] = "ok"
    except (OSError, RuntimeError, ValueError, subprocess.SubprocessError, threading.BrokenBarrierError) as error:
        results.update(status="error", error=str(error))
    finally:
        output.write_text(json.dumps(results, indent=2) + "\n", encoding="utf-8")
    print(f"{results['status']}: {output.as_posix()}")
    if results["status"] != "ok":
        raise SystemExit(results.get("error", "Measurement interrupted"))


if __name__ == "__main__":
    main()
