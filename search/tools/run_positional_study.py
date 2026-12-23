#!/usr/bin/env python3
"""Collect C++ phrase timings/dumps and reconcile exact phrases against source text."""

import argparse
import gzip
import hashlib
import json
import re
import subprocess
from pathlib import Path
from urllib.parse import quote
from urllib.request import Request, urlopen


class PositionalStudy:
    # Independent token rules for this corpus, matching the documented tokenizer alphabet.
    words = re.compile(r"[a-zA-Zа-яА-ЯёЁ0-9]+")
    oracle = [("московский авиационный институт", None), ("московский авиационный институт", 5),
              ("ключевая ставка", None), ("ключевая ставка", 5), ("что где когда", None),
              ("и в", None), ("и и", 3), ("в и на", 5)]

    def __init__(self, base_url: str, cli: Path, index: Path) -> None:
        self.base_url = base_url.rstrip("/")
        self.cli = cli.resolve()
        self.index = index

    def Request(self, route: str, body=None):
        request = Request(self.base_url + route, data=body, headers={"Content-Type": "application/json"})
        with urlopen(request, timeout=300) as response:
            return json.load(response)

    def Dump(self, queries: list[str], mode: str, jumps: bool):
        completed = subprocess.run([str(self.cli), "search", str(self.index), "--mode", mode,
                                    "--jumps", "on" if jumps else "off"],
                                   input=("\n".join(queries) + "\n").encode(), capture_output=True, check=True)
        records = [json.loads(line) for line in completed.stdout.split(b"\n") if line]
        if len(records) != len(queries) or completed.stderr:
            raise ValueError("Unexpected CLI output")
        return records, completed.stdout

    def Run(self, queries_path: Path, corpus: Path, output: Path, dumps: Path) -> None:
        queries = queries_path.read_text(encoding="utf-8").splitlines()
        report = {"index_sha256": hashlib.sha256(self.index.read_bytes()).hexdigest(),
                  "statistics": self.Request("/api/stats"), "modes": {}}
        if report["index_sha256"] != report["statistics"]["index_sha256"]:
            raise ValueError("Upload the selected index into the service before collecting measurements")
        exact = None
        for mode in ("exact", "stem"):
            enabled, data = self.Dump(queries, mode, True)
            disabled, _ = self.Dump(queries, mode, False)
            for a, b in zip(enabled, disabled):
                if a["results"] != b["results"] or a["total"] != b["total"]:
                    raise ValueError("Jumps changed complete ranked results")
            dumps.mkdir(parents=True, exist_ok=True)
            with gzip.open(dumps / f"positional-{mode}.jsonl.gz", "wb") as stream:
                stream.write(data)
            benchmark = self.Request("/api/benchmark", json.dumps(
                {"queries": queries, "mode": mode, "repetitions": 21}).encode())
            examples = []
            for row in enabled:
                page = self.Request("/api/search?mode=" + mode + "&q=" + quote(row["query"]))
                if page["total"] != row["total"] or page["results"] != row["results"][:50]:
                    raise ValueError("HTTP and CLI results differ")
                examples.append({"query": row["query"], "total": row["total"], "top": row["results"][:3]})
            report["modes"][mode] = {"benchmark": benchmark, "examples": examples,
                                    "all_ranked_results_identical_with_jumps_disabled": True}
            if mode == "exact":
                exact = enabled
        report["independent_source_check"] = self.CheckSource(corpus, queries, exact, report["statistics"])
        output.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")

    def CheckSource(self, corpus: Path, queries, exact, statistics):
        expected = [set() for _ in self.oracle]
        needed = {term for phrase, _ in self.oracle for term in phrase.split()}
        documents = 0
        tokens = 0
        for line in corpus.open(encoding="utf-8", newline=""):
            if not line.rstrip("\r\n"):
                continue
            title, _, body = line.rstrip("\r\n").split("\t")
            sequence = [word.lower() for field in (title, body) for word in self.words.findall(self.Decode(field))]
            tokens += len(sequence)
            locations = {term: [] for term in needed}
            for position, token in enumerate(sequence):
                if token in locations:
                    locations[token].append(position)
            for i, (phrase, span) in enumerate(self.oracle):
                terms = phrase.split()
                positions = [locations[term] for term in terms]
                if self.Contains(positions, span):
                    expected[i].add(documents)
            documents += 1
        if documents != statistics["documents"] or tokens != statistics["tokens"]:
            raise ValueError(f"Prepared-corpus counts changed: {documents} documents, {tokens} tokens")
        results = []
        for (phrase, span), wanted in zip(self.oracle, expected):
            query = "«" + phrase + "»" + (f" / {span}" if span is not None else "")
            row = exact[queries.index(query)]
            actual = {hit["id"] for hit in row["results"]}
            if actual != wanted:
                raise ValueError(f"Source oracle disagrees for {query}: {len(actual ^ wanted)} IDs")
            results.append({"query": query, "total": len(wanted), "all_document_ids_equal": True})
        return {"documents": documents, "tokens": tokens, "cases": results,
                "method": "Independent source tokenization; exhaustive ordered chains within each allowed window"}

    @staticmethod
    def Contains(positions, span) -> bool:
        def Extend(term, previous, start):
            if term == len(positions):
                return True
            for position in positions[term]:
                if position <= previous:
                    continue
                if span is None and position != previous + 1:
                    break
                if span is not None and position - start > span:
                    break
                if Extend(term + 1, position, start):
                    return True
            return False

        return bool(positions) and any(Extend(1, position, position) for position in positions[0])

    @staticmethod
    def Decode(value: str) -> str:
        escapes = {"t": "\t", "n": "\n", "r": "\r", "\\": "\\"}
        return re.sub(r"\\([tnr\\])", lambda match: escapes[match[1]], value)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--base-url", default="http://127.0.0.1:8081")
    parser.add_argument("--cli", type=Path, default=Path("build-clion-userver/bin/cli"))
    parser.add_argument("--index", type=Path, default=Path("data/corpus.bin"))
    parser.add_argument("--queries", type=Path, default=Path("data/positional-queries.txt"))
    parser.add_argument("--corpus", type=Path, default=Path("data/corpus.tsv"))
    parser.add_argument("--output", type=Path, default=Path("data/positional-search-metrics.json"))
    parser.add_argument("--dumps", type=Path, default=Path("reports/test-results/corpus-refresh"))
    args = parser.parse_args()
    PositionalStudy(args.base_url, args.cli, args.index).Run(args.queries, args.corpus, args.output, args.dumps)


if __name__ == "__main__":
    main()
