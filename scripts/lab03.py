# SPDX-FileCopyrightText: 2026 BOYZ0221
# SPDX-License-Identifier: Apache-2.0

"""Run and independently summarize the bounded LAB-03 protocol."""
import argparse
import csv
import json
import math
from collections import defaultdict
from pathlib import Path
import statistics as stats
import subprocess
import sys
import time

from evidence import load_bundle
from experiment import write_summary

PATHS = ("upload-direct", "upload-default", "gpu-upload")
PATTERNS = ("full", "sparse", "reuse")
PIPELINE_METRICS = (
    "d3d12_device_create", "root_signature_create", "library_create_empty",
    "create_compute_pso", "first_pipeline_request", "strategy_prepare",
    "prepare_and_first_request", "library_read_file", "library_write_file",
    "library_reload_first_hit", "library_repeated_hit_1",
)


def execute(command, log, timeout):
    start = time.monotonic()
    with log.open("xb") as stream:
        result = subprocess.run(command, stdout=stream, stderr=subprocess.STDOUT, timeout=timeout)
    return result.returncode, round(time.monotonic() - start, 6)


def run_protocol(exe, archive):
    records = []
    for adapter in (0, 1):
        directory = archive / f"adapter-{adapter}"
        directory.mkdir()
        pipeline_log = directory / "pipeline.log"
        code, elapsed = execute(
            [sys.executable, str(Path(__file__).with_name("experiment.py")), "pipeline-pairs",
             exe, directory / "pipeline", "--adapter", str(adapter), "--pairs", "8",
             "--iterations", "3", "--seed", str(201 + 1000 * adapter)], pipeline_log, 590)
        records.append({"module": "pipeline", "adapter": adapter, "exit_code": code, "seconds": elapsed})
        for rep in range(6):
            seed = 300 + rep
            out = directory / f"memory-{rep + 1:02}"
            code, elapsed = execute(
                [exe, "benchmark", "memory", "--out", out, "--adapter", str(adapter),
                 "--iterations", "4", "--seed", str(seed)], directory / (out.name + ".log"), 36)
            records.append({"module": "memory", "adapter": adapter, "rep": rep + 1, "seed": seed,
                            "exit_code": code, "seconds": elapsed})
            if (out / "run.json").is_file():
                write_summary(out, out / "derived" / "summary.json")
        (archive / "GPU_EXECUTIONS.json").write_text(json.dumps(records, indent=2) + "\n", encoding="utf-8")


def metric(samples, name):
    return [float(row[name]["value"]) for row in samples.values() if name in row]


def descriptor(values):
    q1, _, q3 = stats.quantiles(values, n=4, method="inclusive") if len(values) > 1 else (values[0],) * 3
    return {"n": len(values), "p50": stats.median(values), "q1": q1, "q3": q3, "iqr": q3-q1,
            "min": min(values), "max": max(values), "p95": sorted(values)[math.ceil(len(values) * .95)-1]}


def write_csv(path, rows):
    if not rows:
        return
    with path.open("x", encoding="utf-8", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=list(rows[0]))
        writer.writeheader()
        writer.writerows(rows)


def pipeline_analysis(directory):
    pairs = defaultdict(dict)
    statuses = []
    arms_path = directory / "pipeline" / "arms.json"
    if not arms_path.is_file():
        return [], [], statuses
    for entry in json.loads(arms_path.read_text(encoding="utf-8")):
        run = directory / "pipeline" / entry["run"]
        if not (run / "run.json").is_file():
            statuses.append((run.name, "INCOMPLETE", 0))
            continue
        meta, samples, _ = load_bundle(run)
        status = meta["validation_result"]
        statuses.append((run.name, status, len(samples)))
        if status == "PASS" and entry["exit_code"] == 0:
            pairs[entry["pair"]][entry["arm"]] = (entry, meta, samples)
    differences = []
    for pair, arms in pairs.items():
        if set(arms) != {"eager", "lazy"}:
            continue
        (ee, em, ev), (le, lm, lv) = arms["eager"], arms["lazy"]
        fields = ("adapter_luid", "driver_cache_start", "application_cache_start")
        if (ee["seed"] != le["seed"] or ee["seed"] != em["seed"] or le["seed"] != lm["seed"] or
                em["git_commit"] != lm["git_commit"] or
                any(em["configuration"][key] != lm["configuration"][key] for key in fields)):
            raise ValueError("mismatched adapter, source, seed, or cache conditions")
        for name in PIPELINE_METRICS:
            a, b = metric(ev, name), metric(lv, name)
            if not a or not b:
                if not a and not b:
                    continue
                raise ValueError(f"pipeline metric missing arm: {name}")
            a, b = stats.median(a), stats.median(b)
            differences.append({"adapter": directory.name, "luid": em["configuration"]["adapter_luid"],
                                "pair": pair, "seed": ee["seed"], "first": next(iter(arms)), "metric": name,
                                "eager_us": a, "lazy_us": b, "eager_minus_lazy_us": a-b})
    summaries = []
    for name in sorted({row["metric"] for row in differences}):
        rows = [row for row in differences if row["metric"] == name]
        delta = [row["eager_minus_lazy_us"] for row in rows]
        summaries.append({"adapter": directory.name, "luid": rows[0]["luid"], "metric": name,
                          "eager_p50_us": stats.median(row["eager_us"] for row in rows),
                          "lazy_p50_us": stats.median(row["lazy_us"] for row in rows),
                          "negative": sum(v < 0 for v in delta), "positive": sum(v > 0 for v in delta),
                          "zero": sum(v == 0 for v in delta), **descriptor(delta)})
    return differences, summaries, statuses


def memory_analysis(directory, exit_codes):
    grouped = defaultdict(list)
    paired = defaultdict(list)
    statuses = []
    identity = None
    for run in sorted(directory.glob("memory-*")):
        if not run.is_dir():
            continue
        if not (run / "run.json").is_file():
            statuses.append((run.name, "INCOMPLETE", 0))
            continue
        meta, samples, _ = load_bundle(run)
        status = meta["validation_result"]
        statuses.append((run.name, status, len(samples)))
        if status != "PASS":
            continue
        if exit_codes.get(run.name) != 0:
            raise ValueError(f"{run.name}: PASS metadata without a successful recorded exit")
        luid = meta["configuration"]["adapter_luid"]
        config = meta["configuration"]
        actual_identity = (meta["git_commit"], meta["driver_version"], meta["os_version"], luid,
                           config["host_compiler"], config["gpu_upload_heap"], config["gpu_timestamp_hz"])
        if identity is None:
            identity = actual_identity
        elif identity != actual_identity:
            raise ValueError(f"{run.name}: configuration changed across repetitions")
        paths = 3 if config["gpu_upload_heap"] == "supported" else 2
        expected = {(p, mode, size, iteration) for p in range(paths) for mode in range(3)
                    for size in (4096, 65536, 1048576)
                    for iteration in range(int(config["iterations_requested"]))}
        observed = set()
        within = defaultdict(list)
        for sample in samples.values():
            v = {name: float(entry["value"]) for name, entry in sample.items()}
            if (v["checksum_ok"] != 1 or
                any(v[f"readback_hash_{side}"] != v[f"expected_hash_{side}"] for side in ("hi", "lo"))):
                raise ValueError(f"{run.name}: readback hash mismatch")
            path, mode, size, iteration = (int(v[key]) for key in ("path", "pattern", "bytes", "iteration"))
            case_key = path, mode, size, iteration
            if case_key not in expected or case_key in observed:
                raise ValueError(f"{run.name}: unexpected or duplicate memory case")
            observed.add(case_key)
            for name in ("cpu_write", "gpu_stage_copy", "gpu_readback_copy", "fence_wait", "verify", "end_to_end"):
                if name in v:
                    within[(path, PATTERNS[mode], size, "first" if iteration == 0 else "steady", name)].append(v[name])
        if observed != expected:
            raise ValueError(f"{run.name}: incomplete memory matrix")
        medians = {key: stats.median(v) for key, v in within.items()}
        for key, median in medians.items():
            path, *case = key
            grouped[(luid, path, *case)].append(median)
            if path and (0, *case) in medians:
                paired[(luid, path, *case)].append(median - medians[(0, *case)])
    summaries = []
    for kind, collection in (("absolute", grouped), ("delta_vs_upload_direct", paired)):
        for (luid, path, pattern, size, phase, name), numbers in sorted(collection.items()):
            summaries.append({"adapter": directory.name, "luid": luid, "path": PATHS[path], "pattern": pattern,
                              "bytes": size, "phase": phase, "metric": name,
                              "statistic": kind, "unit": "us", **descriptor(numbers)})
    return summaries, statuses


def analyze(archive, destination):
    paired, pipe, memory, status_ledger = [], [], [], {}
    ledger = json.loads((archive / "GPU_EXECUTIONS.json").read_text(encoding="utf-8"))
    for directory in sorted(archive.glob("adapter-*")):
        split, pipe_stats, pipeline_status = pipeline_analysis(directory)
        adapter = int(directory.name.split("-")[-1])
        exit_codes = {f"memory-{row['rep']:02}": row["exit_code"] for row in ledger
                      if row["module"] == "memory" and row["adapter"] == adapter}
        mem_stats, memory_status = memory_analysis(directory, exit_codes)
        paired.extend(split)
        pipe.extend(pipe_stats)
        memory.extend(mem_stats)
        status_ledger[directory.name] = {"pipeline": pipeline_status, "memory": memory_status}
    write_csv(destination / "PIPELINE_PAIRED.csv", paired)
    write_csv(destination / "PIPELINE_STATISTICS.csv", pipe)
    write_csv(destination / "MEMORY_STATISTICS.csv", memory)
    with (destination / "STATUS_LEDGER.json").open("x", encoding="utf-8") as stream:
        stream.write(json.dumps(status_ledger, indent=2) + "\n")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path)
    parser.add_argument("--exe", type=Path, help="Run serial protocol before analyzing; omit to analyze only")
    parser.add_argument("--summary-out", type=Path, help="Existing directory for newly derived files")
    args = parser.parse_args()
    if args.exe:
        run_protocol(args.exe.resolve(), args.archive.resolve())
    analyze(args.archive.resolve(), (args.summary_out or args.archive).resolve())


if __name__ == "__main__":
    main()

