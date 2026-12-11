# SPDX-FileCopyrightText: 2026 BOYZ0221
# SPDX-License-Identifier: Apache-2.0

"""Validate a run bundle and emit a derived JSON evidence report."""
import argparse
import csv
import hashlib
import io
import json
import math
from pathlib import Path
import re
import sys

SCHEMA = Path(__file__).resolve().parents[1] / "schemas" / "run.schema.json"
HEADER = ["sample_id", "metric", "value", "unit", "clock"]
TYPES = {"string": str, "integer": int, "object": dict, "array": list}


def validate_value(value, rules, name):
    if "type" in rules and type(value) is not TYPES[rules["type"]]:
        raise ValueError(f"{name}: wrong type")
    if "const" in rules and (type(value) is not type(rules["const"]) or value != rules["const"]):
        raise ValueError(f"{name}: wrong version")
    if "enum" in rules and value not in rules["enum"]:
        raise ValueError(f"{name}: unsupported value")
    if "minimum" in rules and value < rules["minimum"]:
        raise ValueError(f"{name}: below minimum")
    if "minLength" in rules and len(value.strip()) < rules["minLength"]:
        raise ValueError(f"{name}: empty string")
    if "pattern" in rules and not re.fullmatch(rules["pattern"], value):
        raise ValueError(f"{name}: invalid format")
    if "items" in rules:
        for item in value:
            validate_value(item, rules["items"], name)


def reject_constant(value):
    raise ValueError(f"invalid JSON constant: {value}")


def unique_object(entries):
    result = dict(entries)
    if len(result) != len(entries):
        raise ValueError("duplicate JSON object key")
    return result


def load_bundle(run):
    schema = json.loads(SCHEMA.read_text(encoding="utf-8"))
    metadata_file = run / "run.json"
    samples_file = run / "raw" / "samples.csv"
    metadata_bytes = metadata_file.read_bytes()
    samples_bytes = samples_file.read_bytes()
    metadata = json.loads(metadata_bytes.decode("utf-8"), parse_constant=reject_constant,
                          object_pairs_hook=unique_object)
    if type(metadata) is not dict or set(metadata) != set(schema["required"]):
        raise ValueError("run.json: missing or unknown fields")
    for name, rules in schema["properties"].items():
        validate_value(metadata[name], rules, name)
    if metadata["evidence_kind"] != "synthetic_test" and not int(metadata["git_commit"], 16):
        raise ValueError("zero git_commit is reserved for synthetic tests")
    status = metadata["validation_result"]
    if status != "PASS" and not metadata["status_reason"].strip():
        raise ValueError("FAIL and SKIP require a reason")
    if status == "PASS" and not metadata["sample_count"]:
        raise ValueError("PASS requires samples")
    if status == "SKIP" and metadata["sample_count"]:
        raise ValueError("SKIP requires zero samples")

    samples = {}
    with io.StringIO(samples_bytes.decode("utf-8-sig"), newline="") as stream:
        reader = csv.reader(stream, strict=True)
        if next(reader, None) != HEADER:
            raise ValueError("raw/samples.csv: wrong header")
        for sample, metric, value, unit, clock in reader:
            if not sample.strip() or not metric.strip() or not math.isfinite(float(value)):
                raise ValueError("invalid sample")
            if clock not in {"cpu_qpc", "gpu_queue", "none"}:
                raise ValueError("unknown clock")
            if clock != "none" and unit != metadata["timing_unit"]:
                raise ValueError("timing unit mismatch")
            metrics = samples.setdefault(sample, {})
            if not unit.strip() or metric in metrics:
                raise ValueError("empty unit or repeated sample metric")
            metrics[metric] = {"value": value, "unit": unit, "clock": clock}
    if len(samples) != metadata["sample_count"]:
        raise ValueError("sample count mismatch")
    hashes = {"run.json": hashlib.sha256(metadata_bytes).hexdigest(),
              "raw/samples.csv": hashlib.sha256(samples_bytes).hexdigest()}
    return metadata, samples, hashes


def validate_run(run, *, with_hashes=False):
    metadata, samples, hashes = load_bundle(run)
    row_count = sum(map(len, samples.values()))
    if with_hashes:
        return metadata, row_count, hashes
    return metadata, row_count


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=("validate", "report"))
    parser.add_argument("run", type=Path)
    args = parser.parse_args()
    try:
        metadata, rows, hashes = validate_run(args.run, with_hashes=True)
        status = metadata["validation_result"]
        if args.action == "validate":
            print(f"{status}: bundle valid ({rows} metric rows)")
            return {"PASS": 0, "FAIL": 1, "SKIP": 77}[status]
        report = {
            "experiment_id": metadata["experiment_id"],
            "evidence_kind": metadata["evidence_kind"],
            "validation_result": status,
            "sample_count": metadata["sample_count"],
            "metric_rows": rows,
            "sha256": hashes,
        }
        print(json.dumps(report, indent=2, ensure_ascii=True))
        return {"PASS": 0, "FAIL": 1, "SKIP": 77}[status]
    except (OSError, ValueError, csv.Error) as exc:
        print(f"invalid bundle: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
