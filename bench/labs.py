"""Synthetic local-only WebSocket checks. Latencies include client scheduling."""
import math
import os
import re
import socket
import struct
import time
from contextlib import ExitStack

from tests.e2e.http import connect, upgrade
from tools.harness import Server, curl, require


def frame(payload):
    mask = os.urandom(4)
    n = len(payload)
    length = bytes([128 + n]) if n < 126 else struct.pack("!BH", 254, n)
    return b"\x82" + length + mask + bytes(v ^ mask[i % 4] for i, v in enumerate(payload))


def receive(peer):
    opcode, n = peer.read(2)
    require(opcode == 130 and n <= 126, "frame binário inesperado")
    if n == 126:
        n = int.from_bytes(peer.read(2), "big")
    require(8 <= n <= 4096, "tamanho inesperado")
    data = peer.read(n)
    require(len(data) == n, "frame truncado")
    return data


def exercise(server, app, repetitions=1):
    clients = 100
    pulse = app == "pulse"
    hz, rounds = (4, 12) if pulse else (30, 60)
    rounds *= repetitions
    samples = []
    received = 0
    with ExitStack() as stack:
        sockets = []
        for _ in range(clients):
            sock = stack.enter_context(connect(server.port))
            sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
            peer = stack.enter_context(sock.makefile("rb"))
            upgrade(sock, peer, "/ws/" + app)
            sockets.append((sock, peer))
        start = time.perf_counter()
        for seq in range(rounds):
            if pulse:
                size = (8, 64, 256, 1024, 4096)[seq % 5]
                payload = struct.pack("!I", seq) + bytes([seq % 256]) * (size - 4)
            else:
                payload = struct.pack("!Ibb", seq + 1, seq % 3 - 1, 1)
            frames = [frame(payload) for _ in sockets]
            time.sleep(max(0, start + seq / hz - time.perf_counter()))
            sent = []
            for (sock, _), packet in zip(sockets, frames):
                sent.append(time.perf_counter_ns())
                sock.sendall(packet)
            replies = []
            for slot, (_, peer) in enumerate(sockets):
                data = receive(peer)
                samples.append((time.perf_counter_ns() - sent[slot]) / 1000)
                replies.append(data)
            # Keep validation of earlier replies out of later clients' RTT.
            for slot, data in enumerate(replies):
                received += len(data)
                if pulse:
                    require(data == payload, "eco incorreto")
                else:
                    require(len(data) == 612 and data[:6] == payload[:4] + bytes([slot, clients]),
                            "snapshot inconsistente")
                    for i, (ship, score) in enumerate(struct.iter_unpack("!IH", data[8:-4])):
                        idx, x, y = ship >> 24, (ship >> 12) & 4095, ship & 4095
                        require(idx == i and x < 1000 and y < 600, "posição inconsistente")
                        if idx == slot:
                            require(score == int.from_bytes(data[6:8], "big"), "placar inconsistente")
        elapsed = time.perf_counter() - start
        for sock, peer in sockets:
            sock.sendall(b"\x88\x80" + os.urandom(4))
            require(peer.read(1) == b"\x88", "close ausente")
            peer.read(peer.read(1)[0])
            sock.close()
            peer.close()
    metrics, _, _ = curl(server, "/metrics", app)
    require("vash_connections 1" in metrics.splitlines(), "conexões residuais")
    require(curl(server, "/healthz", app + "-health")[2] == 200, "healthz indisponível")
    samples.sort()
    return dict(clients=clients, verified=len(samples), payload_bytes_received=received,
                peak_rss_kib=server.peak_rss_kib(), residual_connections=0,
                rounds_per_sec=round((rounds - 1) / elapsed, 2),
                rtt_us={f"p{p}": round(samples[math.ceil(len(samples)*p/100)-1])
                        for p in (50, 95, 99)})


def verify(binary, logs, compilers):
    result = {}
    for app, case in (("pulse", "PulseCases.RejectAndRecover"), ("arena", "ArenaCases.RejectWithoutStateChange")):
        for compiler in compilers:
            output = (logs / compiler / "unit.log").read_text()
            ids = re.findall(r"\[ +OK +\] Lab/" + re.escape(case) + r"/(\d+)", output)
            require(set(map(int, ids)) == set(range(1000)), f"casos ausentes em {compiler}/{app}")
        with Server(binary, logs / "labs" / app) as server:
            result[app] = dict(adversarial_cases=1000, **exercise(server, app))
    return result


if __name__ == "__main__":
    import argparse
    import json
    from pathlib import Path

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("binary", type=Path)
    args = parser.parse_args()
    for name in ("pulse", "arena"):
        with Server(args.binary.resolve(), Path("build/extended") / name) as local:
            print(name, json.dumps(exercise(local, name, repetitions=10)), flush=True)
