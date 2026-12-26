import fcntl
import hashlib
import json
import os
import re
import shutil
import tempfile
import time
import uuid
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from xml.etree import ElementTree

from attacks import resource
from bench import labs, measure, ratchet
from tests.e2e.http import end_to_end, strict_http1
from tools import deploy
from tools.harness import ROOT, Server, curl, make_certificate, require, run
from tools.observability import metrics, validate_logs

CLANG = os.environ.get("VASH_CLANGXX", "clang++-18")
GCC = os.environ.get("VASH_GXX", "g++")
JOBS = os.environ.get("VASH_JOBS", "2")
H2SPEC = os.environ.get("VASH_H2SPEC", "h2spec")
SCORE = ROOT / "score.json"


class Score:
    def __init__(self, workspace):
        self.workspace = workspace
        label = time.strftime("%Y%m%d-%H%M%S") + "-" + uuid.uuid4().hex[:8]
        self.logs = ROOT / "build" / "score" / "runs" / label
        self.gates = {}

    def build(self, name, compiler, *, sanitizer="", fuzz=False):
        build = self.workspace / "cmake" / name
        log = self.logs / name
        toolchain = os.environ.get("VASH_TOOLCHAIN")
        options = [f"-DCMAKE_TOOLCHAIN_FILE={Path(toolchain).resolve()}"] if toolchain else []
        run(["cmake", "-S", ROOT, "-B", build, "-DCMAKE_BUILD_TYPE=Release",
             f"-DCMAKE_CXX_COMPILER={compiler}", f"-DVASH_SANITIZER={sanitizer}",
             f"-DVASH_FUZZ={'ON' if fuzz else 'OFF'}", f"-DBUILD_TESTING={'OFF' if fuzz else 'ON'}",
             *options], log / "configure.log", timeout=900)
        targets = ["--target", "fuzz_h1", "fuzz_h2"] if fuzz else []
        run(["cmake", "--build", build, "--parallel", JOBS, *targets], log / "build.log", timeout=900)
        warnings = sum(len(re.findall(r"\bwarning\b", (log / filename).read_text(), flags=re.I))
                       for filename in ("configure.log", "build.log"))
        require(warnings == 0, f"{name} emitiu {warnings} warnings")
        if not sanitizer and not fuzz:
            linkage = log / "linkage.log"
            run(["ldd", build / "vash"], linkage)
            allowed = ("linux-vdso", "libm.so", "libc.so", "ld-linux")
            libraries = [Path(line.split()[0]).name for line in linkage.read_text().splitlines()]
            require(bool(libraries) and all(line.startswith(allowed) for line in libraries),
                    f"{name} depende de bibliotecas além da glibc")
        return build

    def gate(self, name, evaluate):
        print(f"[score] {name}", flush=True)
        start = time.monotonic()
        try:
            details = evaluate()
            result = {"passed": True, **details}
        except Exception as error:
            result = {"passed": False, "error": str(error)}
        result["seconds"] = round(time.monotonic() - start, 3)
        self.gates[name] = result
        print(f"[score] {name} {'OK' if result['passed'] else 'FALHOU'}", flush=True)
        return result

    def publish(self):
        passed = all(gate["passed"] for gate in self.gates.values()) and len(self.gates) == 9
        report = {"schema": 1, "passed": passed, "artifacts": str(self.logs.relative_to(ROOT)),
                  "gates": self.gates}
        self.logs.mkdir(parents=True, exist_ok=True)
        draft = self.logs / "score.json"
        draft.write_text(json.dumps(report, indent=2, ensure_ascii=False, allow_nan=False) + "\n",
                         encoding="utf-8")
        temporary = self.logs / "publish.tmp"
        shutil.copyfile(draft, temporary)
        temporary.replace(SCORE)
        print(f"[score] {SCORE}", flush=True)
        return 0 if passed else 1


def package(binary):
    version = json.loads((ROOT / "vcpkg.json").read_text())["version-string"]
    folder = ROOT / "build" / "release"
    folder.mkdir(parents=True, exist_ok=True)
    target = folder / f"vash-{version}-linux-{os.uname().machine}"
    temporary = target.with_suffix(".tmp")
    shutil.copyfile(binary, temporary)
    if not os.access(temporary, os.X_OK):
        temporary.chmod(0o755)
    temporary.replace(target)
    with binary.open("rb") as source:
        digest = hashlib.file_digest(source, "sha256").hexdigest()
    (folder / f"{target.name}.sha256").write_text(f"{digest}  {target.name}\n")
    run(["sha256sum", "--check", "-"], folder / "verify.log",
        input_data=f"{digest}  {target.relative_to(ROOT)}\n".encode())
    return {"version": version, "path": str(target.relative_to(ROOT)), "sha256": digest}


def h2_limits(binary, directory):
    report = directory / "limits.xml"
    run([binary.with_name("vash_unit"), "--gtest_filter=H2Limits.*", f"--gtest_output=xml:{report}"],
        directory / "limits.log")
    cases = {}
    for case in ElementTree.parse(report).iter("testcase"):
        name = case.attrib["name"]
        require(case.attrib["result"] == "completed", f"teste ausente {name}")
        rss = int(case.find("properties/property[@name='peak_rss_kib']").attrib["value"])
        cases[name] = {"passed": 0 < rss <= resource.RSS_CAP_KIB, "peak_rss_kib": rss}
    require({"ResetBudget", "ContinuationBudget"} <= cases.keys(), "cobertura de limites h2 incompleta")
    return {"passed": all(case["passed"] for case in cases.values()), "mode": "in_process",
            "rss_cap_kib": resource.RSS_CAP_KIB, "cases": cases}


def unit(directory, log, env=None):
    run(["ctest", "--test-dir", directory, "--verbose", "--output-on-failure"], log, env=env)
    output = log.read_text()
    count = re.search(r"\[  PASSED  \] (\d+) tests?\.", output)
    require(count and int(count[1]) > 0, "CTest não reportou testes GoogleTest")
    return int(count[1])


def conformance(server):
    strict = strict_http1(server)
    report = server.directory / "h2spec.xml"
    code = run([H2SPEC, "-h", "127.0.0.1", "-p", server.tls_port, "-t", "-k", "-j", report],
               server.directory / "h2spec.log", timeout=180, check=False)
    suites = ElementTree.parse(report).getroot().findall("testsuite")
    totals = {key: sum(int(suite.attrib[key]) for suite in suites)
              for key in ("tests", "failures", "errors", "skipped")}
    return {
        "passed": bool(strict) and all(case["actual"] == case["expected"] for case in strict.values())
        and code == 0 and totals["tests"] >= 146 and not any(
            totals[key] for key in ("failures", "errors", "skipped")
        ),
        "http1": strict,
        "h2spec": totals,
    }


def main():
    workspace = Path(os.environ.get("VASH_BUILD_DIR", ROOT / "build" / "score")).resolve()
    workspace.mkdir(parents=True, exist_ok=True)
    (ROOT / "build").mkdir(exist_ok=True)
    with (ROOT / "build" / "score.lock").open("w") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        return execute(Score(workspace))


def execute(score):
    release = {}
    keys = None

    def build():
        reports = {}
        for name, compiler in (("clang", CLANG), ("gcc", GCC)):
            try:
                release[name] = score.build(name, compiler)
                reports[name] = {"warnings": 0, "passed": True}
            except Exception as error:
                reports[name] = {"passed": False, "error": str(error)}
        result = {"passed": len(release) == 2, "compilers": reports}
        if result["passed"]:
            result["artifact"] = package(binary())
        return result

    def binary():
        require("clang" in release or "gcc" in release, "build do servidor indisponível")
        return (release["clang"] if "clang" in release else release["gcc"]) / "vash"

    def tls_keys():
        nonlocal keys
        if keys is None:
            keys = make_certificate(score.logs / "tls-fixture")
        return keys

    def correctness():
        cases = {name: unit(path, score.logs / name / "unit.log") for name, path in release.items()}
        ratchet_log = score.logs / "ratchet.log"
        run(["python3", "-m", "unittest", "discover", "-s", "tests/unit", "-v"], ratchet_log)
        require("Ran 0 tests" not in ratchet_log.read_text(), "testes da catraca indisponíveis")
        binary()
        e2e = {}
        for name, path in release.items():
            with Server(path / "vash", score.logs / name / "e2e", tls_keys()) as server:
                e2e[name] = end_to_end(server)
        return {"unit_cases": cases, "ratchet_unit": True, "e2e": e2e,
                "labs": labs.verify(binary(), score.logs, release)}

    def conform():
        with Server(binary(), score.logs / "conformance", tls_keys()) as server:
            return conformance(server)

    def security():
        with Server(binary(), score.logs / "security", tls_keys()) as server:
            details = {}
            for name, probe in (("http1_partial_request_deadlines", resource.deadlines),
                                ("http1_size_limits", resource.sizes),
                                ("http2_size_limits", resource.h2_sizes),
                                ("connection_admission", resource.connections)):
                try:
                    details[name] = {"passed": True, **probe(server)}
                except Exception as error:
                    details[name] = {"passed": False, "error": str(error)}
            framing = {name: case for name, case in strict_http1(server).items() if name.startswith("framing-")}
            details["http1_conflicting_framing"] = {
                "passed": len(framing) >= 2 and all(case["actual"] == 400 for case in framing.values()),
                "cases": framing,
            }
        details["h2_limits"] = h2_limits(binary(), score.logs / "security")
        return {"passed": all(check["passed"] for check in details.values()), "checks": details}

    def sanitize():
        modes = (("asan-ubsan", "address,undefined"), ("tsan", "thread"))
        reports = {}
        for name, sanitizer in modes:
            env = {**os.environ, "ASAN_OPTIONS": "detect_leaks=1:halt_on_error=1",
                   "UBSAN_OPTIONS": "halt_on_error=1:print_stacktrace=1", "TSAN_OPTIONS": "halt_on_error=1"}
            try:
                path = score.build(name, CLANG, sanitizer=sanitizer)
                log = score.logs / name
                cases = unit(path, log / "unit.log", env)
                with Server(path / "vash", log / "e2e", tls_keys(), env) as server:
                    end_to_end(server)
                    report = strict_http1(server)
                    require(all(case["actual"] == case["expected"] for case in report.values()),
                            f"falha HTTP/1.1 com {name}")
                reports[name] = {"passed": True, "findings": 0, "unit_cases": cases, "e2e": True}
            except Exception as error:
                reports[name] = {"passed": False, "error": str(error)}
        return {"passed": all(report["passed"] for report in reports.values()), "sanitizers": reports}

    def fuzz():
        minutes = int(os.environ.get("VASH_FUZZ_MINUTES", "1"))
        require(minutes > 0, "VASH_FUZZ_MINUTES precisa ser positivo")
        path = score.build("fuzz", CLANG, sanitizer="address,undefined", fuzz=True)
        def target(protocol):
            directory = score.logs / "fuzz" / protocol
            seeds = ROOT / "fuzz" / "corpus" / protocol
            count = sum(file.is_file() for file in seeds.iterdir())
            try:
                require(count > 0, f"corpus vazio {protocol}")
                duration = 60 * minutes
                with tempfile.TemporaryDirectory(prefix=f"vash-fuzz-{protocol}-") as temporary:
                    corpus = Path(temporary) / "corpus"
                    shutil.copytree(seeds, corpus)
                    run([path / f"fuzz_{protocol}", corpus, f"-max_total_time={duration}", "-max_len=65536",
                         "-timeout=5", f"-artifact_prefix={directory}/"], directory / "fuzzer.log",
                        timeout=duration + 60, env={**os.environ, "UBSAN_OPTIONS": "halt_on_error=1"})
                output = (directory / "fuzzer.log").read_text()
                completed = re.search(r"Done (\d+) runs in (\d+) second\(s\)", output)
                require(completed and int(completed[1]) > 0 and int(completed[2]) >= duration,
                        f"fuzzer {protocol} terminou antes do prazo")
                return {"passed": True, "crashes": 0, "seeds": count,
                        "executions": int(completed[1]), "fuzz_seconds": int(completed[2])}
            except Exception as error:
                return {"passed": False, "error": str(error)}
        protocols = ("h1", "h2")
        with ThreadPoolExecutor(max_workers=len(protocols)) as pool:
            reports = dict(zip(protocols, pool.map(target, protocols), strict=True))
        return {"passed": all(report["passed"] for report in reports.values()), "targets": reports}

    def performance():
        candidate = measure.measure(binary(), score.logs / "performance", tls_keys())
        saved = ratchet.baseline()
        base_path = os.environ.get("VASH_BASELINE_REFERENCE")
        if base_path:
            ratchet.verify_update(ratchet.baseline(base_path), saved)
        return {"measurement": candidate, **ratchet.compare(saved, candidate)}

    def observable():
        with Server(binary(), score.logs / "observability", tls_keys()) as server:
            initial = metrics(server, "initial")
            require(all(initial[f'vash_writes_total{{protocol="{p}"}}'] == 0 for p in ("h1", "h2")),
                    "contadores de escrita não começaram zerados")
            body, _, status = curl(server, "/healthz", "health")
            require(status == 200 and json.loads(body) == {"status": "ok"}, "schema /healthz")
            curl(server, "/", "h2", protocol="--http2", tls=True)
            samples = metrics(server)
            require(all(samples[f'{name}{{protocol="{p}"}}'] > 0 for p in ("h1", "h2")
                        for name in ("vash_writes_total", "vash_write_bytes_total")),
                    "escritas não contabilizadas")
            require(samples['vash_writes_total{protocol="h1"}'] == 1, "consulta alterou janela de H1")
            require(all(samples[f'vash_requests_total{{protocol="{protocol}"}}'] > 0
                        for protocol in ("h1", "h2")), "telemetria dos protocolos")
        return {"health_status": 200, "metric_samples": len(samples), "json_log_entries": validate_logs(server)}

    for name, evaluate in (
        ("build", build), ("correctness", correctness), ("conformance", conform),
        ("security", security), ("memory", sanitize), ("fuzzing", fuzz),
        ("performance", performance), ("observability", observable),
    ):
        score.gate(name, evaluate)
    score.gate("deploy", lambda: deploy.smoke(score.logs / "deploy"))
    return score.publish()


if __name__ == "__main__":
    raise SystemExit(main())
