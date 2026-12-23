#!/usr/bin/env python3
"""Independent, single-pass corpus measurements for 1.ipynb. This module does not build a search index."""

import argparse
from collections import Counter
import json
from pathlib import Path

from source_statistics import SourceStatistics
from token_statistics import ASCII_TOKEN, OUTSIDE_ALPHABET, TOKEN, UNICODE_TOKEN


class CorpusStatistics(SourceStatistics):
    def __init__(self):
        super().__init__()
        self.by_source = {}
        self.forms = set()
        self.normalized = set()
        self.variants = {key: Counter(tokens=0, code_points=0) for key in ("ascii", "current", "unicode_alnum")}
        self.excluded = Counter()

    def _add_article(self, host: str, url: str, title: str, body: str):
        super()._add_article(host, url, title, body)
        if host not in self.by_source:
            self.by_source[host] = Counter()
        counts = self.by_source[host]
        counts["title_bytes"] += len(title.encode())
        counts["body_bytes"] += len(body.encode())
        counts["text_characters"] += len(title) + len(body)

        # The separator preserves the field boundary without adding searchable characters.
        text = title + "\n" + body
        words = TOKEN.findall(text)
        folded = [word.lower() for word in words]
        unique = set(folded)
        self.forms.update(words)
        self.normalized.update(unique)
        counts["postings"] += len(unique)
        counts["tokens"] += len(words)
        joined = "".join(folded)
        counts["token_characters"] += len(joined)
        counts["token_bytes"] += len(joined.encode())

        self.variants["current"].update(tokens=len(words), code_points=len(joined))
        for name, pattern in (("ascii", ASCII_TOKEN), ("unicode_alnum", UNICODE_TOKEN)):
            runs = pattern.findall(text)
            combined = "".join(runs)
            self.variants[name].update(tokens=len(runs), code_points=len(combined))
            if name == "unicode_alnum":
                self.excluded.update(OUTSIDE_ALPHABET.findall(combined))

    def read(self, corpus: Path) -> dict:
        distribution = super().read(corpus)
        overall = sum(self.by_source.values(), Counter())
        for host, values in self.by_source.items():
            distribution["sources"][host].update(values)
        distribution["overall"].update(overall)
        distribution["overall"].update(
            terms=len(self.normalized), term_characters=sum(map(len, self.normalized)),
            case_sensitive_terms=len(self.forms),
            terms_without_yo=len({word.replace("ё", "е") for word in self.normalized}),
        )
        distribution["tsv_bytes"] = corpus.stat().st_size
        distribution["variants"] = self.variants
        distribution["excluded"] = [
            {"character": item, "code_point": f"U+{ord(item):04X}", "count": count}
            for item, count in self.excluded.most_common(12)
        ]
        return distribution


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("corpus", type=Path)
    print(json.dumps(CorpusStatistics().read(parser.parse_args().corpus), ensure_ascii=False, indent=2))
