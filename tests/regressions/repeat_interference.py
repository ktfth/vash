"""Repeat the structural suite or complete rate-limited H2 downloads on loopback."""
import argparse
import asyncio as aio
import hashlib
import json
import os
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

from bench.interference import H2, SIZE, connect, h1, metrics, now, server, window
from tests.regressions.interference import exercise

QUANTUM = 32768
RATE = 65536


async def transfer_h1(port, row):
    reader, writer = await connect(port, slow=True)
    try:
        start = now()
        if (await h1(reader, writer, b"large"))[1] != SIZE:
            raise ValueError("invalid Content-Length")
        for step in range(1, SIZE // QUANTUM + 1):
            data = await reader.readexactly(QUANTUM)
            if data != b"L" * QUANTUM:
                raise ValueError("invalid HTTP/1.1 body")
            row["bytes"] += len(data)
            await aio.sleep(max(0, start + step * QUANTUM / RATE - now()))
        row["Bps"] = SIZE / (now() - start)
        if ((await h1(reader, writer, b"small"))[1] != 1024
                or await reader.readexactly(1024) != b"s" * 1024):
            raise ValueError("invalid keep-alive response")
        row["short"] += 1
    finally:
        writer.close()


async def transfer(port, row):
    client = H2(*await connect(port), initial_window=QUANTUM)
    try:
        start = now()
        sid = client.request(True)
        for step in range(1, SIZE // QUANTUM + 1):
            target = step * QUANTUM
            while row["bytes"] < target:
                data, end = await client.large.get()
                if not data or data != b"L" * len(data):
                    raise ValueError("closed or invalid DATA")
                row["bytes"] += len(data)
                if row["bytes"] > target or bool(end) != (row["bytes"] == SIZE):
                    raise ValueError("invalid flow control or END_STREAM")
            if step % 8 == 1 or target == SIZE:
                first, size = await client.request()
                if first is None or size != 1024:
                    raise ValueError("invalid short response")
                row["short"] += 1
            await aio.sleep(max(0, start + target / RATE - now()))
            if target < SIZE:
                client.writer.write(window(sid, QUANTUM))
        row["Bps"] = SIZE / (now() - start)
    finally:
        client.stop()
        await aio.gather(client.task, return_exceptions=True)


async def batch(args, index, log):
    cpus = sorted(os.sched_getaffinity(0))
    cpu = cpus[index % len(cpus)]
    ids = range(index, args.count, args.workers)

    async def trial(number, port=None):
        start = now()
        row = dict(id=number + 1, ok=False)
        try:
            if port is None:
                await aio.wait_for(exercise(args.binary), 20)
            else:
                row.update(bytes=0, short=0)
                run = transfer_h1 if args.mode == "h1" else transfer
                await aio.wait_for(run(port, row), 160)
            row["ok"] = True
        except Exception as exc:
            row["error"] = repr(exc)
        row["seconds"] = now() - start
        print(json.dumps(row), file=log, flush=True)
        return row["ok"]

    if args.mode == "structural":
        os.sched_setaffinity(0, {cpu})
        return sum([await trial(i) for i in ids]), {}
    with server(args.binary, cpu) as (_, port):
        tasks = []
        for number in ids:
            tasks.append(aio.create_task(trial(number, port)))
            await aio.sleep(.005)
        passed = sum(await aio.gather(*tasks))
        return passed, await aio.wait_for(metrics(port), 5)


def worker(args, index):
    with (args.out / f"{index}.jsonl").open("x") as log:
        return aio.run(batch(args, index, log))


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("binary", type=Path)
    parser.add_argument("mode", choices=["structural", "download", "h1"])
    parser.add_argument("out", type=Path)
    parser.add_argument("--count", type=int, default=1000)
    parser.add_argument("--workers", type=int, default=10)
    args = parser.parse_args()
    if not __debug__ or not 1 <= args.workers <= args.count:
        parser.error("enable assertions and choose 1..count workers")
    if args.mode != "structural" and args.count > 120 * args.workers:
        parser.error("use at most 120 connections per server")
    args.out.mkdir(parents=True, exist_ok=False)
    start = now()
    digest = hashlib.sha256(args.binary.read_bytes()).hexdigest()
    with ProcessPoolExecutor(args.workers) as pool:
        jobs = [pool.submit(worker, args, i) for i in range(args.workers)]
        results = [job.result() for job in jobs]
    passed = sum(n for n, _ in results)
    summary = dict(mode=args.mode, sha256=digest, count=args.count, passed=passed,
                   failed=args.count-passed, workers=args.workers, seconds=now()-start,
                   metrics=[m for _, m in results])
    print(json.dumps(summary))
    (args.out / "summary.json").write_text(json.dumps(summary, indent=2))
    raise SystemExit(int(passed != args.count))
