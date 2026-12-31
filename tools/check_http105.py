"""Validate the supplied HTTP bibliography without fetching remote content."""
import argparse
import re
from pathlib import Path


def check(text, count=105):
    rows = [s for s in text.splitlines() if s.startswith("| R")]
    ids = []
    for row in rows:
        cells = [s.strip() for s in row.strip("|").split("|")]
        if (len(cells) != 6 or not all(cells)
                or not re.fullmatch(r"R\d{3}", cells[0])
                or not re.fullmatch(r"\[.+\]\(https?://[^/\s)]+/\S*\)", cells[1])):
            raise ValueError(row)
        ids.append(cells[0])
    expected = [f"R{i:03d}" for i in range(1, count + 1)]
    if sorted(ids) != expected:
        raise ValueError(f"{len(set(ids))}/{count} unique, missing {sorted(set(expected)-set(ids))}, "
                         f"duplicates {len(ids)-len(set(ids))}, extra {sorted(set(ids)-set(expected))}")
    return len(ids)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--received-only", action="store_true")
    args = parser.parse_args()
    source = Path(__file__).resolve().parents[1] / "docs/research/http-105.md"
    print(check(source.read_text(encoding="utf8"), 77 if args.received_only else 105))
