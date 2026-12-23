#!/usr/bin/env python3
"""Render saved C++ jump measurements. No indexing or model fitting is performed here."""

import argparse
import json
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt


class JumpPlot:
    def Draw(self, source: Path, output: Path) -> None:
        report = json.loads(source.read_text(encoding="utf-8"))
        candidates = report["candidates"]
        strides = [row["stride"] for row in candidates]
        times = [row["training"]["mean_ms"] * 1000 for row in candidates]
        sizes = [row["index_bytes"] / 1024**2 for row in candidates]
        selected = report["selected_stride"]
        winner = next(row for row in candidates if row["stride"] == selected)
        baseline = report["training_baseline"]["mean_ms"] * 1000

        with plt.rc_context({"font.family": "DejaVu Sans", "font.size": 10}):
            figure, axes = plt.subplots(1, 2, figsize=(12, 4.4), layout="constrained")
            axes[0].plot(strides, times, "o-", color="#13866d", label="С прыжками, обучение")
            axes[0].axhline(baseline, color="#d68527", linestyle="--", label="Без прыжков, обучение")
            axes[0].scatter([selected], [winner["training"]["mean_ms"] * 1000], s=100,
                            facecolors="none", edgecolors="#153b52", linewidths=2, zorder=5)
            axes[0].set_ylabel("Среднее время запроса, мкс")
            axes[0].set_title(f"Выбран шаг {selected} по обучающему пулу")
            axes[0].legend(loc="best", fontsize=9)

            axes[1].plot(strides, sizes, "o-", color="#3678a3", label="BIDX 2.1")
            axes[1].axhline(report["base_index_bytes"] / 1024**2, color="#d68527", linestyle="--",
                           label="BIDX 2.0 без секции прыжков")
            axes[1].set_ylabel("Размер файла, МиБ")
            axes[1].set_title("Цена сохранённых контрольных точек")
            axes[1].legend(loc="best", fontsize=9)
            for axis in axes:
                axis.set_xscale("log", base=2)
                axis.set_xlabel("Шаг S, элементов списка")
                axis.grid(alpha=.2)
            corpus = f"{report['documents']:,} документов" if "documents" in report else "Корпус"
            figure.suptitle(f"{corpus} · {len(report['training_queries'])} обучающих запросов · "
                            f"ускорение на тесте {report['test_speedup']:.2f}×", fontsize=12)
            output.parent.mkdir(parents=True, exist_ok=True)
            figure.savefig(output.with_suffix(".svg"))
            figure.savefig(output.with_suffix(".png"), dpi=180)
            plt.close(figure)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--input", type=Path, default=Path("data/jump-metrics.json"))
    parser.add_argument("--output", type=Path, default=Path("reports/figures/jumps-corpus"))
    args = parser.parse_args()
    JumpPlot().Draw(args.input, args.output)


if __name__ == "__main__":
    main()
