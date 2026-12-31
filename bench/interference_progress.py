"""Low-load functional probe. No capacity or p99 inference."""
import argparse
import asyncio as aio
import json
import os
from pathlib import Path

from bench.interference import H2, connect, download, metrics, now, server
from tests.regressions.interference import small


async def probe(binary, proto, path):
    with server(binary, min(os.sched_getaffinity(0))) as (_, port):
        client = H2(*await connect(port)) if proto == "same" else None
        result = {}
        start = now()
        task = aio.create_task(download(port, proto, client, result))
        with path.open("x") as out:
            try:
                while not task.done():
                    await aio.wait([task], timeout=1)
                    if client and not client.closed:
                        assert (await client.request())[1] == 1024
                    else:
                        await small(port)
                    sample = await metrics(port)
                    sample["t"] = now() - start
                    print(json.dumps(sample), file=out, flush=True)
                    if sample["vash_deadlines_total"]:
                        break
            finally:
                task.cancel()
                await aio.gather(task, return_exceptions=True)
                if client:
                    client.stop()
            result["end"] -= start
            result["start"] -= start
            print(json.dumps(result), file=out)
            print(proto, result, flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("binary")
    parser.add_argument("proto", choices=["same", "h1"])
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    aio.run(aio.wait_for(probe(args.binary, args.proto, args.output), 145))
