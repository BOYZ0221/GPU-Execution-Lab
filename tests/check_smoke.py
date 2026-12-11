# SPDX-FileCopyrightText: 2026 BOYZ0221
# SPDX-License-Identifier: Apache-2.0

"""Check real LAB-02 smoke bundles without launching a benchmark."""
import csv
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
from evidence import load_bundle


def require(condition, description):
    if not condition:
        raise ValueError(description)


def values(sample):
    return {metric: float(entry["value"]) for metric, entry in sample.items()}


def check_memory(config, samples):
    requested = int(config["iterations_requested"])
    paths = {0, 1, 2} if config["gpu_upload_heap"] == "supported" else {0, 1}
    expected = {(path, pattern, size, iteration) for path in paths for pattern in range(3)
                for size in (4096, 65536, 1048576) for iteration in range(requested)}
    observed = set()
    for metrics in samples.values():
        row = values(metrics)
        key = tuple(int(row[key]) for key in ("path", "pattern", "bytes", "iteration"))
        require(key in expected and key not in observed, "unexpected or duplicated memory case")
        observed.add(key)
        require(row["checksum_ok"] == 1 and all(row[f"readback_hash_{half}"] == row[f"expected_hash_{half}"]
                                                 for half in ("hi", "lo")), "memory oracle mismatch")
        require(row["end_to_end"] >= row["fence_wait"] >= 0 and row["gpu_readback_copy"] >= 0,
                "invalid memory timing")
        for n in range(4):
            require(0 <= row[f"gpu_tick_{n}_hi"] < 2**32 and 0 <= row[f"gpu_tick_{n}_lo"] < 2**32,
                    "invalid raw timestamp word")
    require(observed == expected, "incomplete memory matrix")


def check_pipeline(config, samples):
    require(len(samples) == int(config["iterations_requested"]), "pipeline count mismatch")
    require(config["strategy"] in {"eager", "lazy"}, "invalid pipeline arm")
    phases = {"strategy_prepare", "first_pipeline_request", "prepare_and_first_request",
              "library_create_empty", "library_verified_miss", "create_compute_pso",
              "library_store", "library_serialize", "library_read_file", "library_write_file",
              "library_reopen", "library_reload_first_hit", "library_repeated_hit_1",
              "library_repeated_hit_2", "library_repeated_hit_3"}
    require("d3d12_device_create" in samples["0"] and any("root" in key for key in samples["0"]),
            "pipeline common initialization phases missing")
    for metrics in samples.values():
        row = values(metrics)
        require(phases <= row.keys() and all(row[key] >= 0 for key in phases), "invalid pipeline stages")
        require(row["prepare_and_first_request"] >= max(row["strategy_prepare"], row["first_pipeline_request"]),
                "pipeline windows out of order")
        require(0 < row["library_blob_size"] <= 64 * 1024 * 1024, "library size outside bounds")


def check_etw(run, config, samples):
    with (run / "raw" / "app_present.csv").open(encoding="utf-8", newline="") as stream:
        calls = list(csv.DictReader(stream))
    require(len(calls) == int(config["iterations_requested"]) == len(samples), "ETW call count mismatch")
    require(all(int(row["begin_qpc"]) <= int(row["end_qpc"]) for row in calls), "ETW QPC order mismatch")
    if config.get("etw_capture") == "off":
        require(not (run / "raw" / "dxgi_present.etl").exists(), "control unexpectedly contains ETL")
        require(all(set(sample) == {"present_app_duration"} for sample in samples.values()),
                "control unexpectedly contains ETW metrics")
        return
    require(int(config["etw_pairs_matched"]) == len(calls), "ETW pair count mismatch")
    require(all(config[key] == "0" for key in ("etw_events_lost", "etw_log_buffers_lost",
                                               "etw_realtime_buffers_lost")), "ETW trace loss")
    with (run / "raw" / "dxgi_pairs.csv").open(encoding="utf-8", newline="") as stream:
        pairs = list(csv.DictReader(stream))
    require(len(pairs) == len(calls), "ETW derived pair count mismatch")
    for call, pair in zip(calls, pairs):
        require(call["sample_id"] == pair["sample_id"] and pair["pair_status"] == "matched" and
                int(call["begin_qpc"]) <= int(pair["start_qpc"]) <= int(pair["stop_qpc"]) <= int(call["end_qpc"]),
                "ETW pair outside call or bad identity")


def main(targets):
    for target in targets:
        path = Path(target)
        meta, samples, _ = load_bundle(path)
        module, status, config = (meta[key] for key in ("module", "validation_result", "configuration"))
        if status == "PASS":
            require(meta["evidence_kind"] == "measured" and config.get("adapter_luid"), "missing real adapter")
            require(config.get("source_state") in {"committed", "archive_revision"},
                    "build did not identify a clean checkout or a declared archive revision")
            if module == "pipeline":
                check_pipeline(config, samples)
            elif module == "memory":
                check_memory(config, samples)
            else:
                check_etw(path, config, samples)
        elif status != "SKIP":
            raise ValueError(f"{target}: {meta['status_reason']}")
        print(json.dumps({"run": path.name, "module": module, "status": status, "samples": len(samples),
                          "reason": meta["status_reason"]}))


if __name__ == "__main__":
    main(sys.argv[1:])
