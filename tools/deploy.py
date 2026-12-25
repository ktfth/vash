import http.client
import json
import time
import uuid

from tools.harness import require, run


def smoke(directory):
    token = uuid.uuid4().hex[:12]
    image = f"vash-score:{token}"
    name = f"vash-score-{token}"
    built = False
    started = False
    try:
        run(["docker", "build", "-t", image, "."], directory / "build.log", timeout=900)
        built = True
        start = time.monotonic()
        started = True
        run(["docker", "run", "-d", "--name", name, "--read-only", "--cap-drop=ALL",
             "--security-opt=no-new-privileges", "-p", "127.0.0.1::8080", image],
            directory / "run.log", timeout=5)
        port_log = directory / "port.log"
        run(["docker", "port", name, "8080/tcp"], port_log, timeout=5)
        ip, port = port_log.read_text().strip().rsplit(":", 1)
        require(ip == "127.0.0.1", f"publicação inesperada {ip}")
        while (remaining := start + 5 - time.monotonic()) > 0:
            connection = http.client.HTTPConnection(ip, int(port), timeout=min(.25, remaining))
            try:
                connection.request("GET", "/healthz")
                response = connection.getresponse()
                if response.status == 200 and json.loads(response.read()) == {"status": "ok"}:
                    elapsed = time.monotonic() - start
                    require(elapsed < 5, "smoke ultrapassou 5s")
                    connection.request("GET", "/metrics", headers={"X-Forwarded-For": "127.0.0.1"})
                    probe = connection.getresponse()
                    require(probe.status == 404 and b"vash_" not in probe.read(),
                            "métricas disponíveis pela porta publicada")
                    return {"health_status": 200, "readiness_seconds": round(elapsed, 4),
                            "external_metrics_status": probe.status}
            except (OSError, http.client.HTTPException):
                pass
            finally:
                connection.close()
            time.sleep(.05)
        raise RuntimeError("container não ficou pronto em 5s")
    finally:
        if started:
            run(["docker", "logs", name], directory / "container.log", check=False, timeout=5)
            run(["docker", "rm", "-f", name], directory / "cleanup.log", check=False, timeout=10)
        if built:
            run(["docker", "image", "rm", image], directory / "image-cleanup.log", check=False, timeout=10)
