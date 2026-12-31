"""Summarize raw phases without pooling requests across pairs."""
import argparse
import json
from pathlib import Path
from statistics import median


def describe(values):
    return dict(n=len(values), median=median(values), low=min(values), high=max(values))


def compare(path, protocol):
    groups = {}
    for file in sorted(path.glob(f"{protocol}-[0-9]-[AB]-[01].json")):
        _, i, version, mixed = file.stem.split("-")
        groups.setdefault(i, {})[version + mixed] = json.loads(file.read_text())
    rows = []
    for i, phases in groups.items():
        if len(phases) != 4 or not all(p["latency_us"] for p in phases.values()):
            continue
        a, b = phases["A1"], phases["B1"]
        valid = all(p["stable"] for p in phases.values())
        valid &= all(p["slow"]["status"] == "ok" for p in (a, b))
        row = dict(pair=i, valid=valid, n={k: p["n"] for k, p in phases.items()},
                   reduction=1-b["latency_us"][2]/a["latency_us"][2],
                   throughput_loss=1-b["valid_rps"]/a["valid_rps"],
                   reference=a["latency_us"][2])
        for version in "AB":
            base, mixed = phases[version+"0"], phases[version+"1"]
            row[version] = mixed["latency_us"][2]/base["latency_us"][2]
        rows.append(row)
    accepted = [r for r in rows if r["valid"]]
    stats = {key: describe([r[key] for r in accepted])
             for key in ("A", "B", "reduction", "throughput_loss", "reference") if accepted}
    passed = False
    if len(accepted) == 5:
        ref = stats["reference"]
        delta = stats["reduction"]["median"]
        passed = (delta >= .1 and delta > (ref["high"]-ref["low"])/ref["median"]
                  and sum(r["reduction"] > 0 for r in accepted) >= 4
                  and stats["throughput_loss"]["high"] <= .03)
    return dict(pairs=rows, valid_stats=stats, passed=passed)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("directory", type=Path)
    args = parser.parse_args()
    print(json.dumps({p: compare(args.directory, p) for p in ("h1", "same", "split")}, indent=2))
