#!/usr/bin/env python3
"""Recalculate report metrics from C++ search pools and diagnostic relevance judgments."""

import csv
import hashlib
import json
import math
import sys
from pathlib import Path


class LemmatizationEvaluation:
    kModes = ("exact", "stem", "lemma")
    kMetrics = ("p", "dcg", "ndcg", "err", "pool_recall", "mean_ms")

    def __init__(self) -> None:
        self.root = Path(__file__).resolve().parents[1]
        self.data = self.root / "data"
        self.latex = self.root / "reports" / "latex"

    @staticmethod
    def Score(grades: list[int], relevant: int, elapsed: float) -> dict:
        dcg = sum(grade / math.log2(rank + 1) for rank, grade in enumerate(grades, 1))
        ideal = sum(1 / math.log2(rank + 1) for rank in range(1, min(20, relevant) + 1))
        continuation = 1.0
        err = 0.0
        for rank, grade in enumerate(grades, 1):
            err += continuation * grade / 2 / rank
            continuation *= 1 - grade / 2
        return {"p": sum(grades) / 20, "dcg": dcg, "ndcg": dcg / ideal if ideal else 0,
                "err": err, "pool_recall": sum(grades) / relevant if relevant else 0, "mean_ms": elapsed}

    def Run(self) -> None:
        evaluation = json.loads((self.data / "lemma-quality-evaluation.json").read_text())
        manifest = json.loads((self.data / "corpus-manifest.json").read_text())
        if evaluation["index_sha256"] != manifest["statistics"]["index_sha256"]:
            raise ValueError("Evaluation belongs to another index")
        dictionary = self.root / "lemmatization" / "data"
        hashes = [hashlib.sha256((dictionary / name).read_bytes()).hexdigest()
                  for name in ("unimorph-rus.tsv", "supplement.tsv")]
        fingerprint = hashlib.sha256(":".join(hashes).encode()).hexdigest()
        if evaluation["dictionary_fingerprint"] != fingerprint:
            raise ValueError("Evaluation belongs to another lemma dictionary")
        macro = {mode: {name: 0.0 for name in self.kMetrics} for mode in self.kModes}
        queries = evaluation["queries"]
        for query in queries:
            judgments = query["judgments"]
            labels = {row["document_id"]: int(row["relevant"]) for row in judgments}
            wanted = {doc for mode in self.kModes for doc in query["results"][mode]["top_ids"]}
            if len(labels) != len(judgments) or set(labels) != wanted:
                raise ValueError("Duplicate, missing or surplus pool judgments: " + query["id"])
            for mode in self.kModes:
                result = query["results"][mode]
                metrics = self.Score([labels[doc] for doc in result["top_ids"]], sum(labels.values()), result["mean_ms"])
                result["metrics"] = metrics
                for name in self.kMetrics:
                    macro[mode][name] += metrics[name] / len(queries)
        evaluation["macro"] = macro
        evaluation["metric_definition"] = "Binary relevance, P@20 denominator=20, log2 DCG; common three-mode pooled IDCG; ERR satisfaction=grade/2. Pooled recall is not corpus-wide recall. Boolean membership and DocId order."
        (self.data / "lemma-quality-metrics.json").write_text(json.dumps(evaluation, ensure_ascii=False, indent=2) + "\n")
        for name in ("lemma-quality-evaluation.json", "lemma-quality-metrics.json", "lemma-relevance-judgments.json",
                     "lemma-review-evidence.json", "lemma-review-decisions.json"):
            (self.latex / "data" / name).write_bytes((self.data / name).read_bytes())
        self.Table(queries)
        if "--plot" in sys.argv:
            self.Figure(queries)
        results = self.root / "reports/test-results/lemmatization"
        results.mkdir(parents=True, exist_ok=True)
        with (results / "metrics.tsv").open("w") as output:
            writer = csv.writer(output, delimiter="\t")
            writer.writerow(["query", "mode", *self.kMetrics])
            for query in queries:
                for mode in self.kModes:
                    writer.writerow([query["id"], mode, *[query["results"][mode]["metrics"][k] for k in self.kMetrics]])
        print(json.dumps({"queries": len(queries), "judgments": sum(len(q["judgments"]) for q in queries),
                          "macro": macro}, ensure_ascii=False, indent=2))

    def Table(self, queries: list[dict]) -> None:
        lines = [r"\begin{longtable}{P{0.38\linewidth}rrr}", r"\toprule",
                 r"Запрос & exact & stem & lemma \\", r"\midrule\endhead"]
        for query in queries:
            values = " & ".join(f"{query['results'][mode]['metrics']['p']:.2f}" for mode in self.kModes)
            lines.append(query["query"].replace("&", r"\&") + " & " + values + r" \\")
        lines += [r"\bottomrule", r"\end{longtable}"]
        (self.latex / "data/lemma-table.tex").write_text("\n".join(lines) + "\n")

    def Figure(self, queries: list[dict]) -> None:
        import matplotlib
        matplotlib.use("Agg")
        import matplotlib.pyplot as plt

        figure, axis = plt.subplots(figsize=(11, 4.4), constrained_layout=True)
        for offset, mode in enumerate(self.kModes):
            axis.bar([i + (offset - 1) * 0.25 for i in range(len(queries))],
                     [q["results"][mode]["metrics"]["p"] for q in queries], width=0.25, label=mode)
        axis.set_xticks(range(len(queries)), [q["id"] for q in queries])
        axis.set(ylabel="P@20", xlabel="Запрос", ylim=(0, 1.05), title="Точная форма, стемминг и лемматизация")
        axis.legend(ncol=3)
        axis.grid(axis="y", alpha=0.2)
        for extension in ("png", "svg"):
            figure.savefig(self.latex / f"figures/lemmatization-quality.{extension}", dpi=180)
        plt.close(figure)


if __name__ == "__main__":
    LemmatizationEvaluation().Run()
