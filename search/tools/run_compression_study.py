#!/usr/bin/env python3
"""Collect the C++ service's load, traversal and ranked-search measurements."""

import argparse
import json
import platform
from pathlib import Path
from urllib.parse import quote
from urllib.request import Request, urlopen


class CompressionStudy:
    def __init__(self, base_url: str) -> None:
        self.base_url = base_url.rstrip("/")

    def Request(self, route: str, body=None, content_type="application/json"):
        request = Request(self.base_url + route, data=body,
                          headers={"Content-Type": content_type})
        with urlopen(request, timeout=300) as response:
            return json.load(response)

    def Run(self, raw: Path, compressed: Path, output: Path) -> None:
        queries = ["ключевая ставка", "ключевая && ставка", "запуск спутника",
                   "московский авиационный институт", "московский && авиационный && институт",
                   "!несуществующийтерм", "(банк || экономика) !спорт"]
        report = {"platform": platform.platform(), "machine": platform.machine(),
                  "build": "RelWithDebInfo", "rounds": [], "queries": queries,
                  "methodology": ("Three alternating warm-cache uploads per encoding; "
                                  "each search has one warm-up and three timed repetitions.")}
        signatures = None
        for round_number in range(3):
            for encoding, path in [("raw32", raw), ("vbyte", compressed)]:
                statistics = self.Request("/api/index/load?filename=" + quote(path.name),
                                          path.read_bytes(), "application/octet-stream")
                benchmark = self.Request("/api/benchmark", json.dumps(
                    {"queries": queries, "mode": "stem", "repetitions": 3}).encode())

                current = []
                for query in queries:
                    result = self.Request("/api/search?mode=stem&q=" + quote(query))
                    current.append({"query": query, "total": result["total"],
                                    "query_type": result["query_type"], "results": result["results"]})
                if signatures is None:
                    signatures = current
                elif current != signatures:
                    raise ValueError("Raw/compressed ranked results differ")

                report["rounds"].append({"round": round_number + 1, "encoding": encoding,
                                         "statistics": statistics, "search": benchmark})
                output.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
                print(f"{encoding}: round {round_number + 1}, load {statistics['load_ms']:.3f} ms", flush=True)

        report["compression"] = self.Request("/api/benchmark/compression", b'{"repetitions":3}')
        report["search_signatures"] = signatures
        report["ordered_top50_identical"] = True
        output.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--base-url", required=True)
    parser.add_argument("--raw", required=True, type=Path)
    parser.add_argument("--compressed", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()
    CompressionStudy(args.base_url).Run(args.raw, args.compressed, args.output)


if __name__ == "__main__":
    main()
