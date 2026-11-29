#!/usr/bin/env python3
"""Render the C++ compression study's measured sizes and traversal timings."""

import argparse
import json
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt


class CompressionPlot:
    def Render(self, measurements: Path, output: Path) -> None:
        source = json.loads(measurements.read_text(encoding="utf-8"))
        report = source["compression"]
        statistics = source["rounds"][0]["statistics"]
        groups = report["groups"]
        labels = ["Все", "Редкие", "Средние", "Частые"]
        figure, axes = plt.subplots(1, 2, figsize=(11, 4.7), layout="constrained")
        panels = [("raw_bytes", "compressed_bytes", 1048576, "Координатные блоки, МиБ"),
                  ("raw_scan_ms", "compressed_scan_ms", 1, "Полный обход, мс")]
        for axis, (raw, compressed, divisor, title) in zip(axes, panels):
            for offset, key, color, label in [(-0.19, raw, "#b06427", "uint32"),
                                              (0.19, compressed, "#204b38", "gap + Variable Byte")]:
                bars = axis.bar([i + offset for i in range(len(groups))],
                                [group[key] / divisor for group in groups], width=0.38,
                                color=color, label=label)
                axis.bar_label(bars, fmt="%.1f", padding=3, fontsize=8)
            axis.set_xticks(range(len(groups)), labels)
            axis.set_title(title)
            axis.set_ylim(0, axis.get_ylim()[1] * 1.15)
            axis.grid(axis="y", color="#d9dfd5", linewidth=0.7)
            axis.set_axisbelow(True)
            axis.legend(fontsize=8)
            axis.set_facecolor("#fffefa")
        figure.suptitle(f"Сжатие: {statistics['documents']:,} документов, {statistics['tokens']:,} позиций")
        figure.patch.set_facecolor("#fffefa")
        output.parent.mkdir(parents=True, exist_ok=True)
        figure.savefig(output.with_suffix(".svg"))
        figure.savefig(output.with_suffix(".png"), dpi=180)
        plt.close(figure)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("measurements", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    CompressionPlot().Render(args.measurements, args.output)


if __name__ == "__main__":
    main()
