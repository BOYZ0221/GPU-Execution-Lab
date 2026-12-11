# SPDX-FileCopyrightText: 2026 BOYZ0221
# SPDX-License-Identifier: Apache-2.0

"""Render three standalone SVG figures from released aggregate CSVs (stdlib only)."""
import argparse
import csv
from html import escape
from pathlib import Path


def rows(path):
    with path.open(encoding="utf-8", newline="") as stream:
        return list(csv.DictReader(stream))


def draw(path, title, subtitle, note, limits, ticks, series, unit):
    width = 850
    h = 125 + 36 * len(series)
    start, span = 260, 550
    lo, hi = limits

    def x(value):
        return start + (float(value) - lo) * span / (hi - lo)

    def label(px, py, value, size=13):
        return f'<text x="{px}" y="{py}" font-size="{size}">{escape(str(value))}</text>'

    svg = [f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {width} {h}" role="img">',
           f'<title>{escape(title)}</title><desc>{escape(subtitle)}</desc>',
           f'<rect width="{width}" height="{h}" fill="#fff"/>',
           '<g font-family="Segoe UI,Arial,sans-serif" fill="#173047">',
           label(20, 28, title, 20), label(20, 51, subtitle)]
    for tick in ticks:
        xpos = x(tick)
        color = "#52687a" if tick == 0 else "#dde6ec"
        svg.append(f'<path d="M {xpos:.1f} 68 V {h-56}" stroke="{color}"/>')
        svg.append(label(xpos-12, h-36, tick, 12))
    for i, (ident, midpoint, left, right) in enumerate(series):
        y = 84 + 36*i
        color = "#176981" if i % 2 == 0 else "#ad582a"
        svg.extend([label(20, y+4, ident),
                    f'<path d="M{x(left):.1f} {y} H{x(right):.1f}" stroke="{color}" stroke-width="4"/>',
                    f'<circle cx="{x(midpoint):.1f}" cy="{y}" r="5" fill="{color}" stroke="white"/>'])
    svg.extend([label(20, h-36, unit), label(20, h-13, note, 11), "</g></svg>"])
    path.write_text("\n".join(svg)+"\n", encoding="utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("docs", type=Path, help="Directory containing datasets/ and figures/")
    docs = parser.parse_args().docs
    data = docs / "datasets"
    figures = docs / "figures"
    figures.mkdir(exist_ok=True)
    etw = [(r["run"].removeprefix("etw-"), r["p50"], r["q1"], r["q3"])
           for r in rows(data/"etw.csv")]
    draw(figures/"etw.svg", "Present API timing by run", "Dot: median  |  line: Q1–Q3",
         "Source: datasets/etw.csv. 240 or 1,200 calls per run. Capture-on/off are separate processes.",
         (0, 350), range(0, 351, 50), etw, "CPU duration (µs)")
    pipeline = [(f'{r["logical_adapter"]}  {metric}', r["p50"], r["q1"], r["q3"])
                for r in rows(data/"pipeline.csv")
                for key, metric in (("first_pipeline_request", "first request"),
                                    ("prepare_and_first_request", "preparation + first request"))
                if r["metric"] == key]
    draw(figures/"pipeline.svg", "Pipeline cost shifts into preparation", "Paired eager − lazy. Dot: median  |  line: Q1–Q3",
         "Source: datasets/pipeline.csv. Eight process pairs per logical adapter; three samples per arm.",
         (-2600, 400), range(-2500, 401, 500), pipeline, "CPU difference (µs)")
    memory = [(f'{r["logical_adapter"]}  {int(r["bytes"])//1024} KiB  {r["path"]}',
               r["p50"], r["q1"], r["q3"])
              for r in rows(data/"memory.csv")
              if r["phase"] == "steady" and r["pattern"] == "sparse" and r["metric"] == "end_to_end"
              and r["statistic"] == "delta_vs_upload_direct" and r["bytes"] in {"4096", "1048576"}]
    draw(figures/"memory.svg", "Sparse-update timing changes with size", "Path − Upload-direct. Dot: median  |  line: Q1–Q3",
         "Source: datasets/memory.csv. Six processes per logical adapter and condition. End-to-end includes readback.",
         (-220, 60), range(-200, 61, 40), memory, "End-to-end difference (µs)")


if __name__ == "__main__":
    main()

