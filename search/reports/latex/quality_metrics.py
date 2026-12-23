#!/usr/bin/env python3
"""Recalculate report metrics from the attached, index-bound diagnostic judgments."""

import json
import math
from pathlib import Path


class ReportQualityMetrics:
    kNames = ("p", "dcg", "ndcg", "err")

    def __init__(self) -> None:
        self.data = Path(__file__).resolve().parent / "data"

    @staticmethod
    def Evaluate(grades: list[int], depth: int, relevant_in_pool: int) -> dict:
        dcg = sum((2 ** grade - 1) / math.log2(rank + 1) for rank, grade in enumerate(grades, 1))
        ideal = sum(1 / math.log2(rank + 1) for rank in range(1, min(depth, relevant_in_pool) + 1))
        continuation = 1.0
        err = 0.0
        for rank, grade in enumerate(grades, 1):
            satisfaction = (2 ** grade - 1) / 2.0
            err += continuation * satisfaction / rank
            continuation *= 1 - satisfaction
        return {"p": sum(grades) / depth, "dcg": dcg, "ndcg": dcg / ideal if ideal else 0.0, "err": err}

    def Load(self, name: str) -> dict:
        return json.loads((self.data / name).read_text(encoding="utf-8"))

    def Macro(self, rows: list[dict], modes: tuple[str, ...]) -> dict:
        return {mode: {name: sum(row[mode][name] for row in rows) / len(rows) for name in self.kNames}
                for mode in modes}

    @staticmethod
    def Escape(value: str) -> str:
        substitutions = {"&": r"\&", "%": r"\%", "_": r"\_", "#": r"\#", "$": r"\$",
                         "{": r"\{", "}": r"\}", "\\": r"\textbackslash{}"}
        return "".join(substitutions.get(character, character) for character in value)

    def Table(self, filename: str, rows: list[dict], modes: tuple[str, ...], depth: int) -> None:
        columns = r"P{0.36\linewidth}rrrr"
        lines = [r"\begin{longtable}{" + columns + "}", r"\toprule",
                 rf"Запрос / режим & P@{depth} & DCG@{depth} & NDCG@{depth} & ERR@{depth} \\",
                 r"\midrule\endhead"]
        for row in rows:
            lines.append(r"\multicolumn{5}{l}{\parbox{0.91\linewidth}{" + self.Escape(row["query"]) + r"}} \\")
            for mode in modes:
                values = " & ".join(f"{row[mode][name]:.4f}" for name in self.kNames)
                lines.append(self.Escape(mode) + " & " + values + r" \\")
            lines.append(r"\addlinespace")
        lines.extend([r"\bottomrule", r"\end{longtable}"])
        (self.data / filename).write_text("\n".join(lines) + "\n", encoding="utf-8")

    def Lemmatization(self, fingerprint: str) -> dict:
        evaluation = self.Load("lemma-quality-evaluation.json")
        measured = self.Load("lemma-quality-metrics.json")
        source = self.Load("report-sources.json")
        if evaluation["index_sha256"] != fingerprint or measured["index_sha256"] != fingerprint:
            raise ValueError("Lemmatization data belong to another index")
        if evaluation["dictionary_fingerprint"] != source["lemma_dictionary_fingerprint"]:
            raise ValueError("Lemmatization dictionary changed")
        modes = ("exact", "stem", "lemma")
        rows = []
        for sample in evaluation["queries"]:
            labels = {row["document_id"]: int(row["relevant"]) for row in sample["judgments"]}
            wanted = {doc for mode in modes for doc in sample["results"][mode]["top_ids"]}
            if len(labels) != len(sample["judgments"]) or set(labels) != wanted:
                raise ValueError("Incomplete lemmatization pool")
            row = {"id": sample["id"], "query": sample["query"]}
            for mode in modes:
                grades = [labels[doc] for doc in sample["results"][mode]["top_ids"]]
                row[mode] = self.Evaluate(grades, 20, sum(labels.values()))
            rows.append(row)
        macro = self.Macro(rows, modes)
        for mode in modes:
            for name in self.kNames:
                if abs(macro[mode][name] - measured["macro"][mode][name]) > 1e-12:
                    raise ValueError("Lemmatization report metrics differ from the saved evaluation")
        return {"depth": 20, "queries": rows, "macro": macro}

    def Run(self) -> None:
        ranked = self.Load("ranking-evaluation.json")
        morphology = self.Load("morphology-evaluation.json")
        reference = self.Load("morphology-reference.json")
        parity = self.Load("compression-parity.json")
        fingerprint = ranked["index_sha256"]
        if any(value["index_sha256"] != fingerprint for value in (morphology, reference, parity)):
            raise ValueError("Report data belong to different indexes")

        ranking_rows = []
        for query in ranked["queries"]:
            labels = {row["id"]: int(row["relevant"]) for row in query["judgments"]}
            wanted = set(query["baseline_docid"]) | set(query["tfidf"])
            if wanted != set(labels):
                raise ValueError("Incomplete paired top-3 judgments")
            result = {"id": query["id"], "query": query["query"]}
            for mode in ("baseline_docid", "tfidf"):
                result[mode] = self.Evaluate([labels[doc] for doc in query[mode]], 3, sum(labels.values()))
            ranking_rows.append(result)

        morphology_rows = []
        for query, measured in zip(morphology["queries"], reference["queries"], strict=True):
            if query["id"] != measured["id"]:
                raise ValueError("Quality query order changed")
            labels = {row["document_id"]: int(row["relevant"]) for row in query["judgments"]}
            wanted = set(measured["exact"]["top_ids"]) | set(measured["stem"]["top_ids"])
            if set(labels) != wanted:
                raise ValueError("Incomplete top-20 judgments")
            result = {"id": query["id"], "query": query["query"]}
            for mode in ("exact", "stem"):
                result[mode] = self.Evaluate([labels[doc] for doc in measured[mode]["top_ids"]], 20,
                                             sum(labels.values()))
                if abs(result[mode]["p"] - measured[mode]["p_at20"]) > 1e-12:
                    raise ValueError("Precision differs from C++ benchmark")
            morphology_rows.append(result)

        if len(parity["queries"]) != len(ranking_rows) or not all(
                row["all_scores_and_metadata_equal"] for row in parity["queries"]):
            raise ValueError("Missing complete raw/VByte ranked-result parity proof")
        if [row["query"] for row in parity["queries"]] != [row["query"] for row in ranking_rows]:
            raise ValueError("Compression and ranking query pools differ")
        report = {"index_sha256": fingerprint,
                  "definition": "Binary grades, log2 DCG; pooled IDCG; ERR satisfaction=(2^grade-1)/2; macro means",
                  "ranking": {"depth": 3, "queries": ranking_rows,
                              "macro": self.Macro(ranking_rows, ("baseline_docid", "tfidf"))},
                  "morphology": {"depth": 20, "queries": morphology_rows,
                                 "macro": self.Macro(morphology_rows, ("exact", "stem"))}}
        unchanged = report["ranking"]["macro"]["tfidf"]
        report["compression"] = {"depth": 3, "raw32": unchanged, "vbyte": unchanged,
                                 "delta": {name: 0.0 for name in self.kNames}}
        report["lemmatization"] = self.Lemmatization(fingerprint)
        (self.data / "metrics.json").write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n")
        self.Table("ranking-table.tex", ranking_rows, ("baseline_docid", "tfidf"), 3)
        self.Table("morphology-table.tex", morphology_rows, ("exact", "stem"), 20)
        print(json.dumps({key: value.get("macro", value) for key, value in report.items()
                          if key in ("ranking", "morphology", "lemmatization", "compression")}, indent=2))


if __name__ == "__main__":
    ReportQualityMetrics().Run()
