import math
import os
import platform
import re
import shutil
import statistics
import tempfile
from contextlib import contextmanager
from pathlib import Path

from tools.harness import ROOT, Server, require, run

METRICS = ("rps", "p50_us", "p95_us", "p99_us", "rss_kib")
WORKLOAD = "loopback-v1"


def wrk(server, output):
    run(["wrk", "-t2", "-c24", "-d5s", "--timeout", "2s", "-s", ROOT / "bench/wrk.lua",
         server.url()], output, timeout=30)
    row = re.search(r"^VASH_WRK ([\d ]+)$", output.read_text(errors="replace"), re.M)
    require(row, "wrk não publicou percentis")
    requests, duration, p50, p95, p99, *errors = map(int, row[1].split())
    require(requests > 0 and duration > 0 and len(errors) == 5 and not any(errors),
            f"wrk registrou erros {errors}")
    return dict(zip(METRICS, (1_000_000 * requests / duration, p50, p95, p99, server.peak_rss_kib())))


def h2load(server, output):
    requests = 60000
    with tempfile.TemporaryDirectory(prefix="vash-h2load-") as temporary:
        timings = Path(temporary) / "latency.tsv"
        try:
            run(["h2load", "-n", requests, "-c", "16", "-m", "16", "-t", "2",
                 "--alpn-list=h2", f"--log-file={timings}", server.url(tls=True)], output, timeout=45)
            rows = timings.read_text().splitlines()
        finally:
            if timings.is_file():
                shutil.copyfile(timings, output.with_suffix(".tsv"))
    text = output.read_text(errors="replace")
    rate = re.search(r"([\d.]+) req/s", text)
    require(rate and "Application protocol: h2" in text, "h2load não negociou h2")
    latencies = []
    for row in rows:
        _, status, latency = row.split("\t")
        require(status == "200", f"h2load recebeu {status}")
        latencies.append(int(latency))
    require(len(latencies) == requests, f"h2load completou {len(latencies)}/{requests}")
    latencies.sort()
    percentiles = [latencies[math.ceil(requests * p / 100) - 1] for p in (50, 95, 99)]
    return dict(zip(METRICS, (float(rate[1]), *percentiles, server.peak_rss_kib())))


def benchmark_cpus(allowed):
    cores = {}
    for cpu in sorted(allowed):
        topology = Path(f"/sys/devices/system/cpu/cpu{cpu}/topology/thread_siblings_list")
        siblings = topology.read_text().strip() if topology.exists() else str(cpu)
        cores.setdefault(siblings, cpu)
    choices = list(cores.values())
    # Leave the first core available for the OS on machines with enough cores.
    return choices[1:3] if len(choices) > 2 else choices


@contextmanager
def benchmark_server(binary, directory, keys, cpus):
    original = os.sched_getaffinity(0)
    try:
        if len(cpus) == 2:
            os.sched_setaffinity(0, {cpus[0]})
        with Server(binary, directory, keys) as server:
            if len(cpus) == 2:
                os.sched_setaffinity(0, {cpus[1]})
            yield server
    finally:
        os.sched_setaffinity(0, original)


def measure(binary, directory, keys):
    result = {}
    cpus = benchmark_cpus(os.sched_getaffinity(0))
    for protocol, benchmark in {"h1": wrk, "h2": h2load}.items():
        samples = []
        for attempt in range(1, 4):
            folder = directory / f"{protocol}-{attempt}"
            with benchmark_server(binary, folder, keys if protocol == "h2" else None, cpus) as server:
                samples.append(benchmark(server, server.directory / "load.log"))
        result[protocol] = {
            metric: round(statistics.median(sample[metric] for sample in samples), 3)
            for metric in METRICS
        }
        require(all(value > 0 for value in result[protocol].values()), f"métrica zerada para {protocol}")
    cpu = re.search(r"^model name\s*:\s*(.+)$", Path("/proc/cpuinfo").read_text(), re.M)
    return {
        "workload": WORKLOAD,
        "affinity": {"server": cpus[0], "load": cpus[1]} if len(cpus) == 2 else None,
        "profile": os.environ.get("VASH_BENCH_PROFILE", "local-linux"),
        "machine": {"arch": platform.machine(), "cpus": len(os.sched_getaffinity(0)),
                    "cpu": cpu[1] if cpu else platform.processor()},
        "metrics": result,
    }
