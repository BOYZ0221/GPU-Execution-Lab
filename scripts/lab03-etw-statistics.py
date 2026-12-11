# SPDX-FileCopyrightText: 2026 BOYZ0221
# SPDX-License-Identifier: Apache-2.0

"""Recompute LAB-03 Present statistics from the archived QPC and pair records."""
import argparse
import csv
from pathlib import Path

from evidence import load_bundle
from lab03 import descriptor


def read_csv(path):
    with path.open(encoding="utf-8-sig", newline="") as stream:
        return list(csv.DictReader(stream))


def summarize(run):
    meta, _, _ = load_bundle(run)
    config = meta["configuration"]
    calls = read_csv(run / "raw" / "app_present.csv")
    expected = int(config["iterations_requested"])
    if len(calls) != expected or meta["validation_result"] != "PASS":
        raise ValueError(f"{run.name}: incomplete or unsuccessful experiment")
    frequency = int(config["present_qpc_frequency_hz"])
    spans = [(int(row["begin_qpc"]), int(row["end_qpc"])) for row in calls]
    if any(int(row["hresult"]) != 0 or int(row["qpc_frequency_hz"]) != frequency
           for row in calls):
        raise ValueError(f"{run.name}: unexpected Present status or QPC frequency")
    paired = None
    event_count = None
    header_and_session_loss = None
    offset_max_us = None
    if config["etw_capture"] == "on":
        pairs = read_csv(run / "raw" / "dxgi_pairs.csv")
        decoded = read_csv(run / "raw" / "dxgi_events.csv")
        if len(pairs) != expected or len(decoded) != 2 * expected:
            raise ValueError(f"{run.name}: unexpected event counts")
        offsets = []
        for call, pair in zip(calls, pairs, strict=True):
            start, stop = int(pair["start_qpc"]), int(pair["stop_qpc"])
            begin, end = int(call["begin_qpc"]), int(call["end_qpc"])
            if pair["sample_id"] != call["sample_id"] or not begin <= start <= stop <= end:
                raise ValueError(f"{run.name}: event pair outside QPC window")
            offsets.append((start-begin) * 1e6 / frequency)
        paired = len(pairs)
        event_count = len(decoded)
        offset_max_us = max(offsets)
        header_and_session_loss = sum(int(config[key]) for key in (
            "etw_events_lost", "etw_log_buffers_lost", "etw_realtime_buffers_lost",
            "etw_header_buffers_lost", "etw_header_events_lost"))
        if header_and_session_loss:
            raise ValueError(f"{run.name}: capture loss")
    elif (run / "raw" / "dxgi_present.etl").exists():
        raise ValueError(f"{run.name}: control unexpectedly contains ETL")
    return {
        "run": run.name, "capture": config["etw_capture"], "luid": config["adapter_luid"],
        "application_calls": expected, "dxgi_pairs": paired, "dxgi_event_count": event_count,
        "sum_of_loss_fields": header_and_session_loss, "max_entry_offset_us": offset_max_us,
        "qpc_hz": frequency, "occluded_calls": int(config["present_occluded_calls"]),
        "calls_per_second": (expected - 1) * frequency / (spans[-1][0] - spans[0][0]),
        **descriptor([(end-begin) * 1e6/frequency for begin, end in spans]),
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path)
    args = parser.parse_args()
    rows = [summarize(run) for run in sorted(args.archive.glob("etw-*"))
            if run.is_dir() and (run / "run.json").is_file()]
    if not rows:
        parser.error("no ETW run bundles")
    with (args.archive / "ETW_STATISTICS.csv").open("x", encoding="utf-8", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=list(rows[0]))
        writer.writeheader()
        writer.writerows(rows)


if __name__ == "__main__":
    main()

