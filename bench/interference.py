"""Loopback only. Python 3.11+, Linux. Run with python3 -m bench.interference."""
import argparse
import asyncio as aio
import collections
import contextlib
import json
import math
import os
import platform
import resource
import socket
import statistics
import struct
import subprocess
import time
from pathlib import Path

now = time.monotonic
SIZE = 8 << 20
CHUNK = 4096


def frame(kind, stream=0, data=b"", flags=0):
    return len(data).to_bytes(3, "big") + struct.pack("!BBI", kind, flags, stream) + data


def window(stream, amount):
    return frame(8, stream, struct.pack("!I", amount))


async def connect(port, slow=False):
    sock = socket.socket()
    sock.setblocking(False)
    sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
    if slow:
        sock.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 16384)
    try:
        await aio.get_running_loop().sock_connect(sock, ("127.0.0.1", port))
        return await aio.open_connection(sock=sock, limit=16384)
    except BaseException:
        sock.close()
        raise


async def h1(reader, writer, path):
    writer.write(b"GET /" + path + b" HTTP/1.1\r\nHost: localhost\r\n\r\n")
    first = await reader.readexactly(1)
    stamp = now()
    header = first + await reader.readuntil(b"\r\n\r\n")
    if not header.startswith(b"HTTP/1.1 200 "):
        raise ValueError(header.split()[1].decode())
    return stamp, int(header.lower().split(b"content-length: ")[1].splitlines()[0])


class H2:
    """Only the frame subset emitted for these two GET fixtures."""
    def __init__(self, reader, writer, initial_window=CHUNK):
        self.reader, self.writer = reader, writer
        self.pending = {}
        self.last = -1
        self.large = aio.Queue(3)
        self.reset = None
        self.closed = None
        writer.write(b"PRI * HTTP/2.0\r\n\r\nSM\r\n\r\n" +
                     frame(4, data=struct.pack("!HI", 4, initial_window)) + window(0, 1 << 24))
        self.task = aio.create_task(self.receive())

    def request(self, large=False):
        if self.closed:
            raise ConnectionError("closed")
        self.last += 2
        sid = self.last
        # HPACK GET, http, literal :authority and :path, no indexing.
        path = b"/large" if large else b"/small"
        self.writer.write(frame(1, sid, b"\x82\x86\x01\x09localhost\x04\x06" + path, 5))
        if large:
            self.slow_id = sid
            return sid
        future = aio.get_running_loop().create_future()
        self.pending[sid] = [future, None, 0]
        return future

    async def receive(self):
        try:
            while True:
                header = await self.reader.readexactly(9)
                stamp = now()
                kind, flags, sid = struct.unpack("!BBI", header[3:])
                data = await self.reader.readexactly(int.from_bytes(header[:3], "big"))
                if kind == 4 and not flags:
                    self.writer.write(frame(4, flags=1))
                elif kind == 3:
                    code, = struct.unpack("!I", data)
                    if sid == getattr(self, "slow_id", None):
                        self.reset = code
                        await self.large.put((None, True))
                    else:
                        pending = self.pending.pop(sid, None)
                        if pending and not pending[0].done():
                            pending[0].set_exception(ConnectionError(f"reset {code}"))
                elif kind == 7:
                    raise ConnectionError("goaway")
                elif kind in (0, 1):
                    slow = sid == getattr(self, "slow_id", None)
                    if kind == 1:
                        if data[:1] != b"\x88" or flags != 4:
                            raise ValueError("unexpected_headers")
                        if not slow:
                            self.pending[sid][1] = stamp
                    else:
                        self.writer.write(window(0, len(data)))
                        if slow:
                            self.large.put_nowait((data, flags & 1))
                        else:
                            entry = self.pending[sid]
                            if data != b"s" * len(data):
                                raise ValueError("content")
                            entry[2] += len(data)
                            if flags & 1:
                                future, first, size = self.pending.pop(sid)
                                if not future.done():
                                    future.set_result((first, size))
        except Exception as exc:
            self.closed = now()
            for future, _, _ in self.pending.values():
                if not future.done():
                    future.set_exception(exc)
            if not self.large.full():
                self.large.put_nowait((None, True))
        finally:
            self.writer.close()

    def stop(self):
        self.task.cancel()
        self.writer.close()


async def download(port, protocol, shared, result):
    reader = writer = client = None
    total = 0
    start = now()
    result.update(start=start, status="incomplete")
    try:
        if protocol == "h1":
            reader, writer = await connect(port, True)
            if (await h1(reader, writer, b"large"))[1] != SIZE:
                raise ValueError("size")
        else:
            client = shared or H2(*await connect(port))
            sid = client.request(True)
        while total < SIZE:
            if reader:
                data = await reader.readexactly(CHUNK)
            else:
                data, end = await client.large.get()
                if data is None:
                    raise ConnectionError("closed")
                if bool(end) != (total + len(data) == SIZE):
                    raise ValueError("end_stream")
            if not data or data != b"L" * len(data):
                raise ValueError("content")
            total += len(data)
            await aio.sleep(max(0, start + total / 65536 - now()))
            if client and total < SIZE:
                client.writer.write(window(sid, len(data)))
        result["status"] = "ok"
    except Exception as exc:
        result["status"] = type(exc).__name__
    finally:
        stop = now()
        result.update(end=stop, bytes=total, Bps=total / (stop - start))
        if writer:
            writer.close()
        if client and not shared:
            client.stop()


@contextlib.contextmanager
def server(binary, cpu):
    with subprocess.Popen(["taskset", "-c", str(cpu), binary, "--port", "0"],
                          stdout=subprocess.PIPE, text=True) as proc:
        try:
            port = json.loads(proc.stdout.readline())["port"]
            if len(list(Path(f"/proc/{proc.pid}/task").iterdir())) != 1:
                raise RuntimeError("expected one server thread")
            yield proc, port
        finally:
            proc.terminate()
            try:
                proc.wait(5)
            except subprocess.TimeoutExpired:
                proc.kill()
                raise
            if proc.returncode:
                raise RuntimeError(proc.returncode)


async def metrics(port):
    reader, writer = await connect(port)
    try:
        _, size = await h1(reader, writer, b"metrics")
        rows = (await reader.readexactly(size)).decode().splitlines()
        return {k: int(v) for k, v in (line.split() for line in rows if not line.startswith("#"))
                if k in ("vash_deadlines_total", "vash_connections", "vash_connections_refused_total")}
    finally:
        writer.close()


def percentiles(values):
    ordered = sorted(values)
    return [ordered[math.ceil(len(ordered) * q) - 1] for q in (.5, .95, .99)] if ordered else []


def usage(pid):
    path = Path(f"/proc/{pid}")
    rss = int((path / "status").read_text().split("VmHWM:")[1].split()[0])
    return int((path / "schedstat").read_text().split()[0]) / 1e9, rss


async def phase(port, pid, proto, rate, duration, mixed, out):
    pool = aio.Queue()
    shared = None
    writers = []
    slow = {}
    rows = []
    errors = collections.Counter()
    reconnects = 0
    tasks = set()
    if proto != "h1":
        shared = H2(*await connect(port))
    else:
        for _ in range(8):
            pair = await connect(port)
            writers.append(pair[1])
            pool.put_nowait(pair)

    async def request(due):
        nonlocal shared, reconnects
        sent = now()
        error = ""
        first = None
        pair = None
        try:
            async with aio.timeout(2):
                if shared:
                    # Reserve one of Vash's 32 concurrent streams for the
                    # download. Waiting here still counts from scheduled time.
                    async with streams:
                        if shared.closed:
                            async with reconnect:
                                if shared.closed:
                                    shared = H2(*await connect(port))
                                    reconnects += 1
                        first, size = await shared.request()
                else:
                    pair = await pool.get()
                    if not pair:
                        pair = await connect(port)
                        writers.append(pair[1])
                    first, size = await h1(*pair, b"small")
                    if await pair[0].readexactly(size) != b"s" * 1024:
                        raise ValueError("content")
                if size != 1024 or first is None:
                    raise ValueError("invalid")
        except Exception as exc:
            error = type(exc).__name__
            if isinstance(exc, ValueError):
                error += "_" + str(exc)[:24]
            errors[error] += 1
            if pair:
                pair[1].close()
                pair = None
                pool.put_nowait(None)
        finally:
            if pair:
                pool.put_nowait(pair)
        rows.append((due, sent, first, now(), error))

    reconnect = aio.Lock()
    streams = aio.Semaphore(31)
    cpu0, _ = usage(pid)
    gen0 = time.process_time()
    start = now()
    if mixed:
        download_task = aio.create_task(download(port, proto, shared if proto == "same" else None, slow))
    peak = 0
    count = int(rate * duration)
    for i in range(count):
        due = start + i / rate
        if due > now():
            await aio.sleep(due - now())
        if len(tasks) >= 256:
            errors["generator_overflow"] += 1
            break
        task = aio.create_task(request(due))
        tasks.add(task)
        task.add_done_callback(tasks.discard)
        peak = max(peak, len(tasks))
    dispatched = now()
    await aio.gather(*tasks)
    await aio.sleep(max(0, start + duration - now()))
    if mixed:
        if not download_task.done():
            download_task.cancel()
        await aio.gather(download_task, return_exceptions=True)
    elapsed = now() - start
    cpu, rss = usage(pid)
    gen = (time.process_time() - gen0) / elapsed
    counters = await metrics(port)
    if shared:
        shared.stop()
    for w in writers:
        w.close()
    if not out:
        return
    with out.with_suffix(".csv").open("w") as raw:
        raw.write("due_us,dispatch_us,first_us,end_us,error\n")
        for *times, error in rows:
            raw.write(",".join(str(round((t-start)*1e6)) if t else "" for t in times) + "," + error + "\n")
    good = [r for r in rows if not r[4]]
    lat = [round((r[3]-r[0])*1e6) for r in good]
    lag = [round((r[1]-r[0])*1e6) for r in rows]
    offered = len(rows) / max(duration, dispatched-start)
    active = [round((r[3]-r[0])*1e6) for r in good
              if slow and slow["start"] <= r[0] < slow["end"]]
    if slow:
        for k in ("start", "end"):
            slow[k] -= start
    quarters = [percentiles([round((r[1]-r[0])*1e6) for r in rows
                             if j <= 4*(r[0]-start)/duration < j+1]) for j in range(4)]
    rising = (all(quarters) and quarters[-1][0] - quarters[0][0] > 1e6 / rate
              and all(a[0] < b[0] for a, b in zip(quarters, quarters[1:])))
    stable = (not errors and not reconnects and gen < .85 and offered >= .99*rate and not rising
              and elapsed <= 1.03*duration and len(rows) == count)
    result = dict(proto=proto, mixed=mixed, rate=rate, offered=offered, n=len(good),
                  valid_rps=len(good)/elapsed, errors=errors, elapsed=elapsed,
                  latency_us=percentiles(lat), active_us=percentiles(active), active_n=len(active),
                  ttfb_us=percentiles([round((r[2]-r[0])*1e6) for r in good]),
                  dispatch_us=percentiles(lag), quarters=quarters, peak_tasks=peak,
                  server_cpu=(cpu-cpu0)/elapsed, generator_cpu=gen, rss_KiB=rss,
                  stable=stable, slow=slow, counters=counters, reconnects=reconnects)
    out.with_suffix(".json").write_text(json.dumps(result, indent=2))
    print(out.name, result["latency_us"], stable, round(gen, 3), slow, errors, flush=True)
    return result


async def run(args):
    folder = Path(args.output)
    folder.mkdir(parents=True, exist_ok=False)
    server_cpu, client_cpu = sorted(os.sched_getaffinity(0))[:2]
    os.sched_setaffinity(0, {client_cpu})
    (folder / "host.json").write_text(json.dumps(dict(
        platform=platform.platform(), python=platform.python_version(),
        cpu=Path("/proc/cpuinfo").read_text().split("model name")[1].splitlines()[0],
        affinity=[server_cpu, client_cpu], limits=Path("/proc/self/limits").read_text(),
        tls=False, workers=1, seed=None, args=vars(args)), indent=2))
    warm, duration, pairs = (1, 5, 1) if args.quick else (30, 180, 5)
    summary = {}
    for proto in args.protocol:
        ref = 0
        for rate in args.steps:
            with server(args.A, server_cpu) as (proc, port):
                result = await phase(port, proc.pid, proto, rate, 2 if args.quick else 15,
                                     False, folder / f"{proto}-cal-{rate}")
                if not result["stable"]:
                    break
                ref = rate
        if not ref:
            print(proto, "no stable calibration", flush=True)
            summary[proto] = []
            continue
        rate = int(.7 * ref)
        for i in range(pairs):
            for version in ("AB" if i % 2 == 0 else "BA"):
                cases = []
                for mixed in (False, True):
                    name = f"{proto}-{i}-{version}-{int(mixed)}"
                    with server(getattr(args, version), server_cpu) as (proc, port):
                        await phase(port, proc.pid, proto, rate, warm, False, None)
                        cases.append(await phase(port, proc.pid, proto, rate, duration,
                                                 mixed, folder / name))
                base, load = cases
                ratio = (load["latency_us"][-1] / base["latency_us"][-1]
                         if base["latency_us"] and load["latency_us"] else None)
                summary.setdefault(proto + version, []).append(dict(
                    interference=ratio, valid=base["stable"] and load["stable"]
                    and load["slow"]["status"] == "ok"))
                (folder / "pairs.json").write_text(json.dumps(summary, indent=2))
    for key, pairs in summary.items():
        ratios = [p["interference"] for p in pairs if p["valid"]]
        if ratios:
            print(key, len(ratios), statistics.median(ratios), min(ratios), max(ratios))
    if any(not pairs for pairs in summary.values()):
        raise SystemExit("incomplete calibration")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    for name in ("A", "B", "output"):
        parser.add_argument(name)
    parser.add_argument("--quick", action="store_true")
    parser.add_argument("--protocol", nargs="+", choices=["h1", "same", "split"],
                        default=["h1", "same", "split"])
    parser.add_argument("--steps", nargs="+", type=int, default=[500, 1000, 2000, 4000, 8000, 16000])
    aio.run(run(parser.parse_args()))
