"""Structural checks for a VASH_INTERFERENCE binary. No latency thresholds."""
import asyncio as aio
import os
import socket
import struct
import sys

from bench.interference import CHUNK, H2, SIZE, connect, frame, h1, server, window
from tests.e2e.http import websocket
from types import SimpleNamespace


async def small(port):
    reader, writer = await connect(port)
    try:
        assert (await h1(reader, writer, b"small"))[1] == 1024
        assert await reader.readexactly(1024) == b"s" * 1024
    finally:
        writer.close()


async def exercise(binary):
    with server(binary, min(os.sched_getaffinity(0))) as (_, port):
        reader, writer = await connect(port, True)
        assert (await h1(reader, writer, b"large"))[1] == SIZE
        await small(port)
        assert await reader.readexactly(CHUNK) == b"L" * CHUNK
        writer.get_extra_info("socket").setsockopt(socket.SOL_SOCKET, socket.SO_LINGER,
                                                   struct.pack("ii", 1, 0))
        writer.transport.abort()
        await small(port)
        client = H2(*await connect(port))
        try:
            sid = client.request(True)
            for _ in range(3):
                data, end = await client.large.get()
                assert data == b"L" * CHUNK and not end
                # Exhausted stream window, plenty of connection credit.
                assert (await client.request())[1] == 1024
                assert client.large.empty()
                client.writer.write(window(sid, CHUNK))
            client.writer.write(frame(3, sid, struct.pack("!I", 8)))
            assert (await client.request())[1] == 1024
        finally:
            client.stop()
        websocket(SimpleNamespace(port=port), False)
        # Pipeline a second response and check the body boundary and order.
        r, w = await connect(port)
        w.write(b"GET /small HTTP/1.1\r\nHost: localhost\r\n\r\n"
                b"GET /healthz HTTP/1.1\r\nHost: localhost\r\n\r\n")
        assert (await r.readuntil(b"\r\n\r\n")).startswith(b"HTTP/1.1 200 ")
        assert await r.readexactly(1024) == b"s" * 1024
        assert (await r.readuntil(b"\r\n\r\n")).startswith(b"HTTP/1.1 200 ")
        assert await r.readline() == b'{"status":"ok"}' + b"\n"
        w.close()
        reader, writer = await connect(port, True)
        assert (await h1(reader, writer, b"large"))[1] == SIZE
        # SIGTERM with unread output, then close the peer after process exit.
    writer.close()


if __name__ == "__main__":
    aio.run(aio.wait_for(exercise(sys.argv[1]), 20))
