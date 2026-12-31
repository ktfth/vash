"""Bounded admission burst and client-side replication to independent WS echoes."""
import argparse
import asyncio as aio
import json
import os
import resource
import socket
import struct
from pathlib import Path

from bench.interference import metrics, now, percentiles, server, usage
from tests.e2e.http import upgrade
from tests.regressions.interference import small


async def burst(port, pid):
    async def hit():
        try:
            await small(port)
            return "ok"
        except (OSError, aio.IncompleteReadError):
            return "closed"

    # Hold slots with incomplete headers for at most one second.
    peers = []
    start = now()
    try:
        async with aio.timeout(1):
            for _ in range(128):
                _, writer = await aio.open_connection("127.0.0.1", port)
                writer.write(b"GET /")
                peers.append(writer)
            results = await aio.gather(*(hit() for _ in range(32)))
    finally:
        for writer in peers:
            writer.close()
    release = now()
    for _ in range(50):
        if await hit() == "ok":
            break
        await aio.sleep(.01)
    else:
        raise RuntimeError("no recovery")
    return dict(admitted=results.count("ok"), closed=results.count("closed"),
                peak_s=release-start, recovery_s=now()-release,
                rss_KiB=usage(pid)[1], counters=await metrics(port))


async def subscriber(port, delay, start):
    sock = socket.create_connection(("127.0.0.1", port), timeout=2)
    with sock.makefile("rb") as file:
        upgrade(sock, file, "/ws")
    sock.setblocking(False)
    reader, writer = await aio.open_connection(sock=sock)
    sent, latencies, lost = [], [], []
    peak = 0

    async def publish():
        nonlocal peak
        for seq in range(100):
            await aio.sleep(max(0, start + seq * .005 - now()))
            sent.append(now())
            payload = struct.pack("!I", seq)
            mask = os.urandom(4)
            writer.write(b"\x82\x84" + mask + bytes(a ^ b for a, b in zip(payload, mask)))
            peak = max(peak, len(sent)-len(latencies)-len(lost))
            await writer.drain()

    async def consume():
        for seq in range(100):
            await aio.sleep(delay)
            data = await reader.readexactly(6)
            if data != b"\x82\x04" + struct.pack("!I", seq):
                lost.append(seq)
            else:
                latencies.append(round((now()-sent[seq])*1e6))
        writer.write(b"\x88\x80" + os.urandom(4))
        if (await reader.readexactly(2))[0] != 0x88:
            raise ValueError("missing WS close")

    error = None
    tasks = [aio.create_task(f()) for f in (publish, consume)]
    try:
        await aio.gather(*tasks)
    except (ValueError, OSError, aio.IncompleteReadError) as exc:
        error = str(exc)
    finally:
        for task in tasks:
            task.cancel()
        await aio.gather(*tasks, return_exceptions=True)
        writer.close()
    return dict(delay=delay, latency_us=percentiles(latencies), samples_us=latencies,
                peak_outstanding=peak, missing=100-len(latencies), mismatch=lost, error=error)


async def run(binary):
    # Inherited by each server child. Regular release binaries only.
    resource.setrlimit(resource.RLIMIT_AS, (256 << 20, 256 << 20))
    with server(binary, min(os.sched_getaffinity(0))) as (proc, port):
        result = await burst(port, proc.pid)
        start = now() + .1
        result["ws"] = await aio.gather(*(subscriber(port, d, start) for d in (0, 0, .02)))
        return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("binary")
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    with args.output.open("x") as file:
        json.dump(aio.run(aio.wait_for(run(args.binary), 10)), file, indent=2)
