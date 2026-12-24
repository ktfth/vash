from contextlib import ExitStack
from time import monotonic, sleep

from tests.e2e.http import connect, exchange, response
from tools.harness import require, run
from tools.observability import metrics

HEALTH = b"GET /healthz HTTP/1.1\r\nHost: localhost\r\n\r\n"
CONNECTION_CAP = 128
RSS_CAP_KIB = 96 * 1024


def deadlines(server):
    cases = [
        b"GET /healthz HTTP/1.1\r\nHost: local",
        b"POST / HTTP/1.1\r\nHost: localhost\r\nContent-Length: 2\r\n\r\nx",
    ]
    before = metrics(server, "deadline-before")["vash_deadlines_total"]
    start = monotonic()
    with ExitStack() as fixtures:
        peers = [fixtures.enter_context(connect(server.port)) for _ in cases]
        for peer, fixture in zip(peers, cases, strict=True):
            peer.sendall(fixture)
        require(exchange(server.port, HEALTH)[0] == 200, "requisição parcial bloqueou /healthz")
        sleep(2)
        peers[0].sendall(b"h")
        for peer in peers:
            require(peer.recv(1) == b"", "requisição parcial recebeu uma resposta")
    elapsed = monotonic() - start
    require(2.5 <= elapsed < 4.5, f"latência do encerramento {elapsed:.3f}s")
    after = metrics(server, "deadline-after")["vash_deadlines_total"]
    require(after - before == len(cases), "contador de deadlines")
    return {"cases": len(cases), "closure_seconds": round(elapsed, 4)}


def sizes(server):
    prefix = b"POST / HTTP/1.1\r\nHost: localhost\r\n"
    cases = {
        "header": (prefix + b"X: " + b"a" * 16384 + b"\r\n\r\n", 431),
        "uri": (b"GET /" + b"a" * 2048 + b" HTTP/1.1\r\nHost: localhost\r\n\r\n", 414),
        "fixed_body": (prefix + b"Content-Length: 65537\r\n\r\n", 413),
        "chunked_body": (prefix + b"Transfer-Encoding: chunked\r\n\r\n10001\r\n", 413),
    }
    results = {
        name: {"expected": expected, "actual": exchange(server.port, request, rejected=True)[0]}
        for name, (request, expected) in cases.items()
    }
    require(all(case["actual"] == case["expected"] for case in results.values()), str(results))
    return results


def h2_sizes(server):
    upload = server.directory / "body-65537.bin"
    upload.write_bytes(b"x" * 65537)
    cases = {
        "header": ("/", ["-H", "x-fixture: " + "a" * 16384]),
        "uri": ("/" + "a" * 2048, []),
        "body": ("/", ["--data-binary", f"@{upload}"]),
    }
    responses = {}
    for name, (path, arguments) in cases.items():
        log = server.directory / f"h2-limit-{name}.log"
        code = run(["curl", "--http2", "--noproxy", "*", "--cacert", server.keys[0],
                    "--max-time", "5", "--silent", "--show-error", *arguments,
                    server.url(path, tls=True)], log, check=False)
        responses[name] = code
    require(all(code == 92 for code in responses.values()), f"limites HTTP/2 {responses}")
    require(exchange(server.port, HEALTH)[0] == 200, "limites HTTP/2 afetaram /healthz")
    return {"curl_stream_errors": responses}


def connections(server):
    over_cap = 4
    before = metrics(server, "connections-before")["vash_connections_refused_total"]
    with ExitStack() as sockets:
        for _ in range(CONNECTION_CAP - 1):
            transport = sockets.enter_context(connect(server.port))
            peer = sockets.enter_context(transport.makefile("rb"))
            transport.sendall(HEALTH)
            require(response(peer)[0] == 200, "admissão antes do limite")
        peak = metrics(server, "connections-peak")["vash_connections"]
        require(peak == CONNECTION_CAP, f"conexões no pico {peak}")
        last = sockets.enter_context(connect(server.port))
        last_peer = sockets.enter_context(last.makefile("rb"))
        last.sendall(HEALTH)
        require(response(last_peer)[0] == 200, "última vaga indisponível")
        for _ in range(over_cap):
            with connect(server.port) as extras:
                try:
                    closed = extras.recv(1) == b""
                except ConnectionResetError:
                    closed = True
                require(closed, "servidor admitiu conexão acima do limite")
        rss = server.peak_rss_kib()
        require(rss <= RSS_CAP_KIB, f"RSS no pico {rss} KiB > {RSS_CAP_KIB} KiB")
    after = metrics(server, "connections-after")
    require(after["vash_connections"] == 1, "conexões não foram liberadas")
    require(after["vash_connections_refused_total"] - before == over_cap, "contador de recusas")
    return {"peak_connections": peak, "refused": over_cap, "peak_rss_kib": rss,
            "rss_cap_kib": RSS_CAP_KIB}
