import argparse
import json
import math
from pathlib import Path

from bench.measure import METRICS, WORKLOAD
from tools.harness import ROOT, require

FILE = ROOT / "baseline.json"
TOLERANCE = 0.05


def baseline(path=FILE):
    saved = json.loads(Path(path).read_text())
    require(saved["schema"] == 1 and saved["tolerance"] == TOLERANCE and saved["workload"] == WORKLOAD,
            "baseline incompatível com o workload")
    return saved


def verify_update(previous, current):
    for name, profile in previous["profiles"].items():
        require(name in current["profiles"], f"perfil removido do baseline {name}")
        updated = current["profiles"][name]
        require(profile["machine"] == updated["machine"], f"hardware alterado no perfil {name}")
        for protocol in ("h1", "h2"):
            for metric in METRICS:
                before = profile["metrics"][protocol][metric]
                after = updated["metrics"][protocol][metric]
                require(all(math.isfinite(value) and value > 0 for value in (before, after)),
                        "métrica de performance inválida")
                improves = after >= before if metric == "rps" else after <= before
                require(improves, f"baseline enfraquecido em {name}.{protocol}.{metric}")


def compare(saved, candidate):
    profile = saved["profiles"].get(candidate["profile"])
    if not profile:
        return {"passed": False, "reason": "perfil sem baseline aceito", "regressions": []}
    if profile["machine"] != candidate["machine"]:
        return {"passed": False, "reason": "hardware do perfil difere do baseline", "regressions": []}
    require(candidate["workload"] == saved["workload"], "workload incompatível")
    failures = []
    for protocol in ("h1", "h2"):
        for metric in METRICS:
            reference = profile["metrics"][protocol][metric]
            measured = candidate["metrics"][protocol][metric]
            require(all(math.isfinite(value) and value > 0 for value in (reference, measured)),
                    "métrica de performance inválida")
            regression = (reference - measured if metric == "rps" else measured - reference) / reference
            if regression > TOLERANCE + 1e-12:
                failures.append({"metric": f"{protocol}.{metric}", "baseline": reference,
                                 "measured": measured, "regression_percent": round(regression * 100, 3)})
    return {"passed": not failures, "regressions": failures}


def validate_candidate(saved, gates):
    required = {"build", "correctness", "conformance", "security", "memory", "fuzzing",
                "observability", "deploy"}
    require(required <= gates.keys() and all(gate.get("passed") is True
            for name, gate in gates.items() if name != "performance"),
            "o relatório precisa incluir todos os gates e aprovar os demais antes da aceitação")
    current = gates["performance"]["measurement"]
    require(current["workload"] == saved["workload"], "workload incompatível")
    require(set(current["metrics"]) == {"h1", "h2"}, "protocolos ausentes")
    for values in current["metrics"].values():
        require(set(values) == set(METRICS) and all(type(value) in (int, float)
                and math.isfinite(value) and value > 0 for value in values.values()),
                "métrica inválida no candidato")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--accept-score", metavar="SCORE_JSON", required=True, type=argparse.FileType(encoding="utf-8"))
    args = parser.parse_args()
    saved = baseline()
    report = json.load(args.accept_score)
    gates = report["gates"]
    validate_candidate(saved, gates)
    current = gates["performance"]["measurement"]
    profile = saved["profiles"].get(current["profile"])
    metrics = current["metrics"]
    if profile:
        require(compare(saved, current)["passed"], "candidato regride em relação ao baseline")
        for protocol, values in metrics.items():
            for metric, value in values.items():
                reference = profile["metrics"][protocol][metric]
                values[metric] = max(reference, value) if metric == "rps" else min(reference, value)
    saved["profiles"][current["profile"]] = {"machine": current["machine"], "metrics": metrics}
    staged = FILE.with_suffix(".tmp")
    staged.write_text(json.dumps(saved, indent=2, sort_keys=True) + "\n")
    staged.replace(FILE)


if __name__ == "__main__":
    main()
