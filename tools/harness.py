from __future__ import annotations

import json
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def run(args, log, *, timeout=60, env=None, check=True, input_data=None):
    log = Path(log)
    log.parent.mkdir(parents=True, exist_ok=True)
    command = [str(arg) for arg in args]
    with log.open("wb") as output:
        result = subprocess.run(
            command, cwd=ROOT, stdout=output, stderr=subprocess.STDOUT,
            timeout=timeout, env=env, input=input_data, check=False,
        )
    if check and result.returncode:
        tail = log.read_text(errors="replace").splitlines()[-12:]
        raise RuntimeError(f"{command[0]} retornou {result.returncode} em {log}\n" + "\n".join(tail))
    return result.returncode


def make_certificate(directory):
    directory.mkdir(parents=True, exist_ok=True)
    cert, key = directory / "cert.pem", directory / "key.pem"
    run(
        ["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "1",
         "-subj", "/CN=localhost", "-addext", "subjectAltName=DNS:localhost,IP:127.0.0.1",
         "-keyout", key, "-out", cert],
        directory / "openssl.log",
    )
    return cert, key


class Server:
    def __init__(self, binary, directory, keys=None, env=None):
        self.binary = binary
        self.directory = directory
        self.keys = keys
        self.env = env
        self.stdout = directory / "server.jsonl"
        self.stderr = directory / "server.stderr"

    def __enter__(self):
        self.directory.mkdir(parents=True, exist_ok=True)
        arguments = [self.binary, "--port", "0"]
        if self.keys:
            arguments += ["--tls-port", "0", "--cert", self.keys[0], "--key", self.keys[1]]
        with self.stdout.open("wb") as output, self.stderr.open("wb") as errors:
            self.process = subprocess.Popen(arguments, cwd=ROOT, env=self.env, stdout=output, stderr=errors)
        self.pid = self.process.pid
        try:
            until = time.monotonic() + 5
            while time.monotonic() < until:
                line = self.stdout.read_bytes().partition(b"\n")
                if line[1]:
                    started = json.loads(line[0])
                    require(started["event"] == "listening", f"servidor falhou em {self.stderr}")
                    self.port = started["port"]
                    self.tls_port = started["tls_port"]
                    return self
                require(self.process.poll() is None, f"servidor encerrou em {self.stderr}")
                time.sleep(.025)
            raise RuntimeError(f"servidor sem prontidão em {self.stdout}")
        except BaseException:
            self.__exit__(*sys.exc_info())
            raise

    def __exit__(self, error_type, *_):
        if self.process.poll() is None:
            self.process.terminate()
        try:
            code = self.process.wait(timeout=8)
        except subprocess.TimeoutExpired:
            self.process.kill()
            self.process.wait()
            if error_type is None:
                raise RuntimeError(f"servidor não encerrou em {self.stderr}")
            return
        if error_type is None:
            require(code == 0, f"servidor retornou {code} em {self.stderr}")
            require(not self.stderr.read_bytes(), f"servidor escreveu em {self.stderr}")

    def url(self, path="/", *, tls=False):
        if tls:
            return f"https://127.0.0.1:{self.tls_port}{path}"
        return f"http://127.0.0.1:{self.port}{path}"

    def peak_rss_kib(self):
        for line in Path(f"/proc/{self.pid}/status").read_text().splitlines():
            if line.startswith("VmHWM:"):
                return int(line.split()[1])
        raise RuntimeError("VmHWM indisponível")


def curl(server, path, label, *, protocol="--http1.1", tls=False, extra=()):
    log = server.directory / f"{label}.log"
    options = ["--cacert", server.keys[0]] if tls else []
    run(["curl", "--noproxy", "*", "--fail", "--silent", "--show-error", "--max-time", "5",
         "--write-out", "\n%{http_version} %{http_code}", protocol, *options, *extra,
         server.url(path, tls=tls)], log)
    body, _, suffix = log.read_text().rpartition("\n")
    version, code = suffix.split()
    return body, version, int(code)
