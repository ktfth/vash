"""Check a stalled stream, a stopped reader, and subsequent connection reuse."""
import asyncio as aio
import os
import sys

from bench.interference import CHUNK, H2, SIZE, connect, h1, metrics, server
from tests.regressions.interference import small


async def exercise(binary):
    with server(binary, min(os.sched_getaffinity(0))) as (_, port):
        reader, writer = await connect(port, slow=True)
        client = H2(*await connect(port))
        try:
            assert (await h1(reader, writer, b"large"))[1] == SIZE
            client.request(True)
            assert await client.large.get() == (b"L" * CHUNK, 0)
            # Withhold stream credit, keep the connection active and verify
            # that only the exhausted stream is reset with CANCEL.
            while client.reset is None:
                assert (await client.request())[1] == 1024
                await aio.sleep(.1)
            assert client.reset == 8
            assert (await client.request())[1] == 1024
            while True:
                counters = await metrics(port)
                if counters["vash_connections"] == 2:  # H2 plus this metrics request
                    break
                await aio.sleep(.1)
            assert counters["vash_deadlines_total"] == 2
            assert counters["vash_connections_refused_total"] == 0
            assert (await client.request())[1] == 1024
            await small(port)
        finally:
            writer.close()
            client.stop()
            await aio.gather(client.task, return_exceptions=True)


if __name__ == "__main__":
    aio.run(aio.wait_for(exercise(sys.argv[1]), 15))
