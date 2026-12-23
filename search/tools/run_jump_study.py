#!/usr/bin/env python3
"""Save training-selected jump measurements returned by the C++ service."""

import argparse
import json
import platform
from datetime import datetime, timezone
from pathlib import Path
from urllib.request import Request, urlopen


class JumpStudy:
    def __init__(self, base_url: str) -> None:
        self.base_url = base_url.rstrip("/")

    def Run(self, output: Path, repetitions: int, batch_size: int, mode: str) -> None:
        with urlopen(self.base_url + "/api/stats", timeout=60) as response:
            statistics = json.load(response)
        options = {"repetitions": repetitions, "batch_size": batch_size, "mode": mode}
        request = Request(self.base_url + "/api/benchmark/jumps", data=json.dumps(options).encode(),
                          headers={"Content-Type": "application/json"})
        with urlopen(request, timeout=600) as response:
            report = json.load(response)
        if report["index_sha256"] != statistics["index_sha256"]:
            raise ValueError("The active index changed during the jump study")
        report["documents"] = statistics["documents"]
        report["terms"] = statistics["terms"]
        report["tokens"] = statistics["tokens"]
        report["active_stride"] = statistics["jump_stride"]
        report["environment"] = {"platform": platform.platform(), "machine": platform.machine(),
                                  "build": "RelWithDebInfo", "measured_at": datetime.now(timezone.utc).isoformat()}
        report["methodology"] = (
            "C++ steady_clock; one warm-up per query; repetitions of batches; "
            "catalog construction excluded. Select the minimum training mean before evaluating held-out queries. "
            "No elapsed-time acceptance threshold; compare all result IDs before timing.")
        output.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
        print(f"Selected stride: {report['selected_stride']}; held-out speedup: {report['test_speedup']:.3f}x")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--base-url", default="http://127.0.0.1:8081")
    parser.add_argument("--output", type=Path, default=Path("data/jump-metrics.json"))
    parser.add_argument("--repetitions", type=int, default=21)
    parser.add_argument("--batch-size", type=int, default=20)
    parser.add_argument("--mode", choices=["stem", "exact"], default="stem")
    args = parser.parse_args()
    JumpStudy(args.base_url).Run(args.output, args.repetitions, args.batch_size, args.mode)


if __name__ == "__main__":
    main()
