import json
import re

from tools.harness import curl, require

COUNTERS = {
    "vash_connections_accepted_total", "vash_connections_refused_total",
    "vash_requests_total", "vash_requests_rejected_total", "vash_deadlines_total",
    "vash_websocket_upgrades_total",
    "vash_writes_total", "vash_write_bytes_total", "vash_writes_ge_1ms_total",
}
TIMINGS = {f"vash_write_p{p}_microseconds" for p in (50, 95, 99)}
BY_PROTOCOL = TIMINGS | {"vash_requests_total", "vash_writes_total", "vash_write_bytes_total",
                         "vash_writes_ge_1ms_total"}


def metrics(server, label="metrics"):
    text, version, status = curl(server, "/metrics", label)
    require((version, status) == ("1.1", 200), "endpoint /metrics")
    definitions = {}
    samples = {}
    for line in text.splitlines():
        if line.startswith("# TYPE "):
            _, _, name, kind = line.split()
            require(name not in definitions, f"definição duplicada {name}")
            definitions[name] = kind
        else:
            matched = re.fullmatch(r'([a-z_][a-z_0-9]*)(\{protocol="(?:h1|h2)"\})? ([0-9]+)', line)
            require(matched, f"amostra inválida {line}")
            name, labels, value = matched.groups()
            key = name + (labels or "")
            require(key not in samples, f"amostra duplicada {key}")
            samples[key] = int(value)
    require(definitions == {**dict.fromkeys(TIMINGS | {"vash_connections"}, "gauge"),
                            **dict.fromkeys(COUNTERS, "counter")},
            "schema das definições /metrics")
    require(set(samples) == ((set(definitions) - BY_PROTOCOL) |
                             {f'{name}{{protocol="{p}"}}' for name in BY_PROTOCOL for p in ("h1", "h2")}),
            "schema das amostras /metrics")
    for p in ("h1", "h2"):
        suffix = f'{{protocol="{p}"}}'
        times = [samples[f"vash_write_p{q}_microseconds" + suffix] for q in (50, 95, 99)]
        require(times == sorted(times), f"percentis inválidos em {p}")
        require(samples["vash_writes_ge_1ms_total" + suffix] <= samples["vash_writes_total" + suffix],
                f"total de escritas lentas inválido em {p}")
    return samples


def validate_logs(server):
    schemas = {
        "listening": {"port", "tls_port"},
        "stopped": {"connections_accepted", "connections_refused", "requests_rejected"},
    }
    entries = [json.loads(line) for line in server.stdout.read_text().splitlines()]
    require([entry["event"] for entry in entries] == list(schemas), "sequência de eventos do servidor")
    for entry in entries:
        keys = schemas[entry["event"]]
        require(set(entry) == keys | {"event"}, "schema JSON dos logs")
        require(all(type(entry[key]) is int and entry[key] >= 0 for key in keys), "campos dos logs")
    require((entries[0]["port"], entries[0]["tls_port"]) == (server.port, server.tls_port),
            "portas registradas nos logs")
    return len(entries)
