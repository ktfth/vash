import json
import re

from tools.harness import curl, require

COUNTERS = {
    "vash_connections_accepted_total", "vash_connections_refused_total",
    "vash_requests_total", "vash_requests_rejected_total", "vash_deadlines_total",
    "vash_websocket_upgrades_total",
}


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
            matched = re.fullmatch(r'([a-z_]+)(\{protocol="(?:h1|h2)"\})? ([0-9]+)', line)
            require(matched, f"amostra inválida {line}")
            name, labels, value = matched.groups()
            key = name + (labels or "")
            require(key not in samples, f"amostra duplicada {key}")
            samples[key] = int(value)
    require(definitions == {"vash_connections": "gauge", **dict.fromkeys(COUNTERS, "counter")},
            "schema das definições /metrics")
    require(set(samples) == ((set(definitions) - {"vash_requests_total"}) |
                             {'vash_requests_total{protocol="h1"}', 'vash_requests_total{protocol="h2"}'}),
            "schema das amostras /metrics")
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
