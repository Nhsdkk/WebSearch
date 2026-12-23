#!/usr/bin/env python3
"""Measure decoded news articles in the crawler's TSV export. No database or network access."""

import argparse
import hashlib
import json
from pathlib import Path
from statistics import median
from urllib.parse import urlsplit

from token_statistics import decode_field


class ArticleStatistics:
    def __init__(self):
        self.urls = set()
        self.contents = set()
        self.sizes = []

    def add(self, url: str, fingerprint: bytes, text_bytes: int):
        self.urls.add(url)
        self.contents.add(fingerprint)
        self.sizes.append(text_bytes)

    def report(self) -> dict:
        count = len(self.sizes)
        total = sum(self.sizes)
        return {
            "documents": count,
            "unique_urls": len(self.urls),
            "repeated_title_body_pairs": count - len(self.contents),
            "text_bytes": total,
            "mean_bytes": total / count if count else None,
            "median_bytes": median(self.sizes) if count else None,
        }


class SourceStatistics:
    def __init__(self):
        self.overall = ArticleStatistics()
        self.by_host = {}
        self.digest = hashlib.sha256()

    def read(self, corpus: Path) -> dict:
        with corpus.open("rb") as stream:
            for number, line in enumerate(stream, 1):
                self.digest.update(line)
                try:
                    self._add_record(line.decode("utf-8").rstrip("\r\n"))
                except ValueError as error:
                    raise ValueError(f"Invalid record on line {number}: {error}") from error

        return {
            "corpus_sha256": self.digest.hexdigest(),
            "overall": self.overall.report(),
            "sources": {host: group.report() for host, group in self.by_host.items()},
        }

    def _add_record(self, line: str):
        title, url, body = (decode_field(value) for value in line.split("\t"))
        host = urlsplit(url).hostname
        if not (host and title.strip() and body.strip()):
            raise ValueError("Missing host, title or article body")

        self._add_article(host, url, title, body)

    def _add_article(self, host: str, url: str, title: str, body: str):
        title_bytes, body_bytes = title.encode(), body.encode()
        # A length prefix prevents a change of field boundary from producing the same pair.
        digest = hashlib.sha256(len(title_bytes).to_bytes(8, "big") + title_bytes + body_bytes).digest()
        size = len(title_bytes) + len(body_bytes)
        if host not in self.by_host:
            self.by_host[host] = ArticleStatistics()
        self.by_host[host].add(url, digest, size)
        self.overall.add(url, digest, size)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("corpus", type=Path)
    args = parser.parse_args()
    print(json.dumps(SourceStatistics().read(args.corpus), ensure_ascii=False, indent=2))
