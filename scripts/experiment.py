# SPDX-FileCopyrightText: 2026 BOYZ0221
# SPDX-License-Identifier: Apache-2.0

"""Archive a run and summarize comparable samples, or execute paired pipeline arms."""
import argparse
import csv
import hashlib
import json
import math
from pathlib import Path
import random
import statistics
import subprocess

from evidence import load_bundle


def summarize(run):
    metadata, samples, hashes = load_bundle(run)
    row_count = sum(map(len, samples.values()))
    status = metadata["validation_result"]
    groups = {}
    if status == "PASS":
        for metrics in samples.values():
            case = ""
            if metadata["module"] == "memory":
                case = "/".join(metrics[key]["value"] for key in ("path", "pattern", "bytes"))
                case += "/first" if float(metrics["iteration"]["value"]) == 0 else "/steady"
            for key, row in metrics.items():
                if row["clock"] == "none":
                    continue
                group = (case, key, row["clock"], row["unit"])
                groups.setdefault(group, []).append(float(row["value"]))
    stats = [
        {"case": case, "metric": metric, "clock": clock, "unit": unit, "n": len(values),
         "p50": statistics.median(values), "p95": sorted(values)[math.ceil(len(values) * 0.95) - 1]}
        for (case, metric, clock, unit), values in sorted(groups.items())
    ]
    for path in sorted((run / "raw").iterdir()):
        if path.is_file() and not path.is_symlink():
            name = path.relative_to(run).as_posix()
            if name not in hashes:
                with path.open("rb") as stream:
                    digest = hashlib.sha256()
                    for block in iter(lambda: stream.read(1024 * 1024), b""):
                        digest.update(block)
                    hashes[name] = digest.hexdigest()
    return {"status": status, "evidence_kind": metadata["evidence_kind"],
            "git_commit": metadata["git_commit"], "sample_count": metadata["sample_count"],
            "metric_rows": row_count, "p95_method": "nearest rank, descriptive",
            "sha256": hashes, "statistics": stats}


def write_summary(run, destination):
    report = summarize(run)
    destination.parent.mkdir(exist_ok=True)
    with destination.open("x", encoding="utf-8") as stream:
        json.dump(report, stream, indent=2)
        stream.write("\n")
    return report


def compare_presentmon(run, input_file, version):
    metadata, _, _ = load_bundle(run)
    if metadata["module"] != "etw" or metadata["validation_result"] != "PASS":
        raise ValueError("PresentMon comparison requires a PASS ETW run")
    config = metadata["configuration"]
    pid = int(config["present_process_id"])
    with input_file.open(encoding="utf-8-sig", newline="") as stream:
        reader = csv.DictReader(stream)
        if not reader.fieldnames or "ProcessID" not in reader.fieldnames:
            raise ValueError("PresentMon CSV lacks ProcessID")
        derived_rows = sum(row["ProcessID"] == str(pid) for row in reader)
    return {
        "presentmon_version": version,
        "application_calls": int(config["present_calls_recorded"]),
        "paired_dxgi_calls": int(config["etw_pairs_matched"]),
        "presentmon_rows_for_pid": derived_rows,
        "displayed_frames": None,
        "scope": "Count-only comparison; caller must supply same-capture CSV. No row-to-frame matching."
    }


def execute_pairs(args):
    args.out.mkdir()
    deployment = []
    arm_samples = {}
    rng = random.Random(args.seed)
    # Randomly choose the first pair's order, then balance first arm exposure.
    first_arm = rng.choice(("eager", "lazy"))
    for pair in range(args.pairs):
        order = ("eager", "lazy") if (pair % 2 == 0) == (first_arm == "eager") else ("lazy", "eager")
        for arm in order:
            pair_seed = args.seed + pair * args.iterations
            run = args.out / f"pair-{pair + 1:02}-{arm}"
            command = [str(args.exe.resolve()), "benchmark", "pipeline", "--out", str(run.resolve()),
                       "--adapter", str(args.adapter), "--strategy", arm, "--seed", str(pair_seed),
                       "--iterations", str(args.iterations)]
            with (args.out / (run.name + ".log")).open("wb") as log:
                completed = subprocess.run(command, stdout=log, stderr=subprocess.STDOUT, timeout=36)
            deployment.append({"pair": pair + 1, "arm": arm, "run": run.name,
                               "seed": pair_seed, "exit_code": completed.returncode})
            (args.out / "arms.json").write_text(json.dumps(deployment, indent=2) + "\n", encoding="utf-8")
            if (run / "run.json").is_file():
                summary = write_summary(run, run / "derived" / "summary.json")
                for item in summary["statistics"]:
                    key = arm, item["metric"], item["clock"], item["unit"]
                    arm_samples.setdefault(key, []).append(item["p50"])
            if completed.returncode:
                return completed.returncode
    statistics_by_arm = [
        {"arm": arm, "metric": metric, "clock": clock, "unit": unit, "n_processes": len(values),
         "p50_of_process_medians": statistics.median(values),
         "p95_of_process_medians": sorted(values)[math.ceil(len(values) * 0.95) - 1]}
        for (arm, metric, clock, unit), values in sorted(arm_samples.items())
    ]
    (args.out / "arm_statistics.json").write_text(json.dumps(statistics_by_arm, indent=2) + "\n",
                                                    encoding="utf-8")
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="action", required=True)
    summary = sub.add_parser("summarize")
    summary.add_argument("run", type=Path)
    comparison = sub.add_parser("compare-presentmon")
    comparison.add_argument("run", type=Path)
    comparison.add_argument("csv", type=Path)
    comparison.add_argument("--version", required=True)
    pairs = sub.add_parser("pipeline-pairs")
    pairs.add_argument("exe", type=Path)
    pairs.add_argument("out", type=Path)
    pairs.add_argument("--adapter", type=int, default=0, choices=range(32))
    pairs.add_argument("--pairs", type=int, default=2, choices=range(1, 9))
    pairs.add_argument("--iterations", type=int, default=2, choices=range(1, 9))
    pairs.add_argument("--seed", type=int, default=1)
    args = parser.parse_args()
    try:
        if args.action == "summarize":
            report = write_summary(args.run, args.run / "derived" / "summary.json")
            print(report["status"])
            return {"PASS": 0, "FAIL": 1, "SKIP": 77}[report["status"]]
        if args.action == "compare-presentmon":
            print(json.dumps(compare_presentmon(args.run, args.csv, args.version), indent=2))
            return 0
        if not 0 <= args.seed <= (2**32 - args.pairs * args.iterations):
            parser.error("seed plus pair index must fit uint32")
        return execute_pairs(args)
    except (OSError, ValueError, KeyError, subprocess.TimeoutExpired) as error:
        parser.exit(1, f"experiment: {error}\n")


if __name__ == "__main__":
    raise SystemExit(main())
