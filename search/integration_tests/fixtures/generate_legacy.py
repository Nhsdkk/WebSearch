#!/usr/bin/env python3
"""Deterministic small BIDX 1.x fixtures, independently packed from FORMAT.md."""

import hashlib
import json
import struct
from pathlib import Path


class LegacyFixtures:
    def Build(self, minor: int) -> bytes:
        documents = b""
        for document in range(3):
            title = b"!"
            url = f"https://legacy.test/{document}".encode()
            documents += struct.pack("<II", len(title), len(url)) + title + url
        terms = struct.pack("<IIQQ", 1, 0, 0, 1) + b"a"
        terms += struct.pack("<IIQQ", 1, 0, 1, 2) + b"b"
        sections = [(1, documents, 3), (2, terms, 2), (3, struct.pack("<III", 0, 0, 1), 3),
                    (4, struct.pack("<QQQQ", 9, 4, 4, 2), 1)]
        if minor >= 1:
            sections.append((5, struct.pack("<QQ", 1000000, 2000000), 1))
        if minor >= 2:
            sections.append((6, struct.pack("<QQ", 2, 2), 2))
        offset = 64 + 32 * len(sections)
        directory = b""
        for kind, data, count in sections:
            directory += struct.pack("<IIQQQ", kind, 0, offset, len(data), count)
            offset += len(data)
        header = struct.pack("<8sHHIIIQQQQQ", b"BIDX\r\n\x1a\n", 1, minor, 64, len(sections), 0,
                             3, 2, offset, 64, 0)
        return header + directory + b"".join(data for _, data, _ in sections)

    def Save(self, directory: Path) -> None:
        files = []
        for minor in range(3):
            data = self.Build(minor)
            name = f"legacy-1.{minor}.bin"
            (directory / name).write_bytes(data)
            files.append({"name": name, "minor": minor, "sha256": hashlib.sha256(data).hexdigest()})
        manifest = {"provenance": "Independent struct.pack according to FORMAT.md; no product index writer used.",
                    "documents": [{"title": "!", "url": f"https://legacy.test/{i}", "text": text}
                                  for i, text in enumerate(["a a b", "b", ""])],
                    "files": files,
                    "cases": [{"query": q, "ids": ids} for q, ids in
                              [("a", [0]), ("a b", [0]), ("a || b", [0, 1]), ("!a", [1, 2])]]}
        (directory / "legacy.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    LegacyFixtures().Save(Path(__file__).parent)
