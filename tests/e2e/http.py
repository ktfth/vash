import base64
import hashlib
import json
import os
import socket
import ssl

from tools.harness import ROOT, curl, require, run


def connect(port):
    return socket.create_connection(("127.0.0.1", port), timeout=5)


def response(peer, *, head=False):
    start = peer.readline()
    require(start.startswith(b"HTTP/1.1 "), f"resposta HTTP inválida {start!r}")
    headers = {}
    while True:
        line = peer.readline()
        if line == b"\r\n":
            break
        require(bool(line), "resposta HTTP terminou nos cabeçalhos")
        key, value = line.split(b":", 1)
        headers[key.lower()] = value.strip()
    size = 0 if head else int(headers.get(b"content-length", b"0"))
    payload = peer.read(size)
    require(len(payload) == size, "corpo HTTP truncado")
    return int(start.split()[1]), headers, payload


def exchange(port, request, *, rejected=False):
    with connect(port) as sock, sock.makefile("rb") as peer:
        sock.sendall(request)
        status, headers, payload = response(peer)
        if rejected:
            require(headers.get(b"connection") == b"close", "rejeição HTTP preservou keep-alive")
            try:
                remainder = peer.read(1)
            except ConnectionResetError:
                remainder = b""
            require(remainder == b"", "conexão rejeitada continuou emitindo dados")
        return status, payload


def upgrade(sock, peer, path):
    key = base64.b64encode(os.urandom(16))
    sock.sendall(b"GET " + path.encode() + b" HTTP/1.1\r\nHost: localhost\r\nConnection: Upgrade\r\n"
                 b"Upgrade: websocket\r\nSec-WebSocket-Version: 13\r\nSec-WebSocket-Key: "
                 + key + b"\r\n\r\n")
    status, headers, _ = response(peer)
    expected = base64.b64encode(hashlib.sha1(
        key + b"258EAFA5-E914-47DA-95CA-C5AB0DC85B11").digest())
    require(status == 101 and headers[b"sec-websocket-accept"] == expected,
            "upgrade WebSocket inválido")


def websocket(server, tls, path="/ws"):
    port = server.tls_port if tls else server.port
    context = ssl.create_default_context(cafile=server.keys[0]) if tls else None
    with connect(port) as transport:
        sock = context.wrap_socket(transport, server_hostname="localhost") if tls else transport
        with sock, sock.makefile("rb") as peer:
            upgrade(sock, peer, path)
            mask = b"mask"
            samples = {"/ws": [(1, b"vash"), (2, b"\x00\x01\x02")],
                       "/ws/pulse": [(2, b"abcdefgh")], "/ws/arena": [(2, b"\0\0\0\1\1\0")]}
            for opcode, message in samples[path]:
                masked = bytes(value ^ mask[i % 4] for i, value in enumerate(message))
                sock.sendall(bytes((0x80 | opcode, 0x80 | len(message))) + mask + masked)
                size = 18 if path == "/ws/arena" else len(message)
                require(peer.read(2) == bytes((0x80 | opcode, size)), "frame WebSocket inválido")
                data = peer.read(size)
                if path == "/ws/arena":
                    require(len(data) == size and data[:6] == b"\0\0\0\1\0\1", "estado Arena inválido")
                else:
                    require(data == message, "eco WebSocket incorreto")
            sock.sendall(b"\x88\x80" + mask)
            close = peer.read(2)
            require(len(close) == 2 and close[0] == 0x88, "close WebSocket ausente")
            require(len(peer.read(close[1])) == close[1], "close WebSocket truncado")


def end_to_end(server):
    for label, protocol, tls, version in [
        ("http1", "--http1.1", False, "1.1"), ("https1", "--http1.1", True, "1.1"),
        ("h2c", "--http2-prior-knowledge", False, "2"), ("h2", "--http2", True, "2"),
    ]:
        body, actual_version, status = curl(server, "/healthz", label, protocol=protocol, tls=tls)
        require((json.loads(body), actual_version, status) == ({"status": "ok"}, version, 200), label)
        app, negotiated, status = curl(server, "/app", label + "-studio", protocol=protocol, tls=tls)
        require((app, negotiated, status) == ((ROOT / "src/app.html").read_text(), version, 200),
                f"resposta do Órbita incompleta em {label}")
        for name in ("pulse", "arena"):
            page, ver, status = curl(server, "/" + name, label + name, protocol=protocol, tls=tls)
            require((page, ver, status) == ((ROOT / f"src/{name}.html").read_text(), version, 200),
                    f"{name} incompleto em {label}")
        for path, name in [("/", "home"), ("/app", "studio"), ("/arena", "arena"), ("/pulse", "pulse")]:
            headers, _, _ = curl(server, path, label + "-headers-" + name, protocol=protocol,
                                 tls=tls, extra=("--head",))
            check_browser_policy(headers.lower().splitlines(), label + path)
        sample, _, _ = curl(server, "/metrics", label + "-metrics", protocol=protocol, tls=tls)
        require("vash_requests_total" in sample, f"métricas locais ausentes em {label}")

    request = b"GET / HTTP/1.1\r\nHost: localhost\r\n\r\n"
    with connect(server.port) as sock, sock.makefile("rb") as peer:
        # Exercise both large header storage and multiple body reads before reuse.
        sock.sendall(b"POST / HTTP/1.1\r\nHost: localhost\r\nX-Note: " + b"x" * 2048
                     + b"\r\nContent-Length: 65536\r\n\r\n" + b"a" * 65536 + request)
        code, _, payload = response(peer)
        require((code, payload) == (200, b"vash\n"), "POST no limite de corpo")
        code, _, payload = response(peer)
        require(code == 200 and b"<title>Vash</title>" in payload, "GET após POST no limite")
    with connect(server.port) as sock, sock.makefile("rb") as peer:
        sock.sendall(request.replace(b"GET", b"HEAD") + request)
        status, headers, payload = response(peer, head=True)
        status_get, fields, home = response(peer)
        check_browser_policy([k.decode() + ": " + v.decode() for k, v in fields.items()], "GET /")
        require(status_get == 200 and fields[b"content-type"].startswith(b"text/html")
                and b"<title>Vash</title>" in home and b'href="/app"' in home, "home HTTP/1.1")
        require(len(home) <= 1585 and b'href="/pulse"' in home and b'href="/arena"' in home,
                "links ou orçamento de bytes da página inicial")
        require(status == 200 and int(headers[b"content-length"]) == len(home) and payload == b"", "HEAD h1")
        sock.sendall(b"GET / HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n")
        code, closed, last = response(peer)
        require(code == 200 and last == home and closed.get(b"connection") == b"close"
                and peer.read(1) == b"", "resposta em cache ignorou o fechamento da conexão")
    body, version, status = curl(server, "/", "h2-head", protocol="--http2", tls=True, extra=("--head",))
    require(status == 200 and version == "2" and f"content-length: {len(home)}" in body.lower().splitlines(), "HEAD h2")
    body, version, status = curl(server, "/", "h2-post", protocol="--http2", tls=True, extra=("-d", "abc"))
    require((body, version, status) == ("vash\n", "2", 200), "POST h2")

    websocket(server, False)
    websocket(server, True)
    for path in ("/ws/pulse", "/ws/arena"):
        for tls in (False, True):
            websocket(server, tls, path)
    log = server.directory / "tls11.log"
    code = run(["openssl", "s_client", "-tls1_1", "-cipher", "DEFAULT:@SECLEVEL=0",
                "-connect", f"127.0.0.1:{server.tls_port}"], log, check=False, input_data=b"")
    require(code != 0 and "alert protocol version" in log.read_text(errors="replace"), "TLS 1.1 aceito")
    for version in (ssl.TLSVersion.TLSv1_2, ssl.TLSVersion.TLSv1_3):
        context = ssl.create_default_context(cafile=server.keys[0])
        context.minimum_version = context.maximum_version = version
        context.set_alpn_protocols(["h2"])
        with connect(server.tls_port) as transport, context.wrap_socket(
            transport, server_hostname="localhost",
        ) as secure:
            require(secure.selected_alpn_protocol() == "h2", f"ALPN ausente em {version.name}")
    # Per lab, GET + HEAD over four protocols and upgrades over WS + WSS.
    return {"protocols": 4, "websocket_transports": 2, "minimum_tls": "1.2",
            "cases": 31 + 2 * (2 * 4 + 2) + 1}


def check_browser_policy(lines, label):
    require("x-content-type-options: nosniff" in lines, f"nosniff ausente em {label}")
    require(any(line.startswith("content-security-policy: ") and "frame-ancestors 'none'" in line
                for line in lines), f"política de frames ausente em {label}")


def strict_http1(server):
    reports = {}
    for path in sorted((ROOT / "tests/regressions").glob("http1*.json")):
        for case in json.loads(path.read_text()):
            name = case["id"]
            require(name not in reports, f"caso duplicado {name}")
            status = exchange(server.port, case["request"].encode("ascii"), rejected=case["status"] >= 400)[0]
            reports[name] = {"expected": case["status"], "actual": status}
    require(bool(reports), "sem casos HTTP/1.1")
    return reports
