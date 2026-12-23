#!/usr/bin/env python3
"""Measure GridFS file lengths for the exact URL set of a local TSV. No site requests or database writes."""

import argparse
from datetime import datetime, timezone
import hashlib
import json
from pathlib import Path
import sys
from urllib.parse import urlsplit

from export_corpus import read_environment
from token_statistics import decode_field


class StoredHtmlStatistics:
    def __init__(self, corpus: Path):
        digest = hashlib.sha256()
        self.urls = {}
        with corpus.open("rb") as stream:
            for line in stream:
                digest.update(line)
                _, raw_url, _ = line.decode("utf-8").split("\t")
                url = decode_field(raw_url)
                if url in self.urls or not urlsplit(url).hostname:
                    raise ValueError("Expected a single article for each valid URL")
                self.urls[url] = None
        self.sha256 = digest.hexdigest()

    def match_pages(self, connection):
        connection.set_session(readonly=True)
        with connection.cursor(name="websearch_corpus_urls") as cursor:
            cursor.itersize = 10000
            cursor.execute("SELECT id::text, url FROM pages")
            for page_id, url in cursor:
                if url in self.urls:
                    if self.urls[url] is not None:
                        raise ValueError("Ambiguous page identifier for a corpus URL")
                    self.urls[url] = page_id
        connection.rollback()

    def measure(self, files):
        page_hosts = {key: urlsplit(url).hostname for url, key in self.urls.items() if key is not None}
        result = {host: {"documents": 0, "matched": 0, "stored_html_bytes": 0}
                  for host in sorted(set(urlsplit(url).hostname for url in self.urls))}
        for url in self.urls:
            result[urlsplit(url).hostname]["documents"] += 1
        latest = None
        keys = {"_id": 1, "length": 1, "uploadDate": 1}
        # A concurrent refresh may replace files while the cursor is open. Retry only unmatched IDs.
        for attempt in range(2):
            if not page_hosts or (attempt and len(page_hosts) > 10000):
                break
            query = {"_id": {"$in": list(page_hosts)}} if attempt else {}
            with files.find(query, keys, batch_size=10000) as cursor:
                for file in cursor:
                    host = page_hosts.pop(str(file["_id"]), None)
                    if host is None:
                        continue
                    totals = result[host]
                    totals["matched"] += 1
                    totals["stored_html_bytes"] += int(file["length"])
                    if latest is None or latest < file["uploadDate"]:
                        latest = file["uploadDate"]
        total = {field: sum(row[field] for row in result.values())
                 for field in ("documents", "matched", "stored_html_bytes")}
        for row in [*result.values(), total]:
            row["mean_stored_html_bytes"] = row["stored_html_bytes"] / row["matched"] if row["matched"] else None
        return {
            "corpus_sha256": self.sha256,
            "measured_at": datetime.now(timezone.utc).isoformat(),
            "latest_matched_upload_utc": latest.isoformat() if latest else None,
            "missing_page_ids": sum(key is None for key in self.urls.values()),
            "missing_files": len(page_hosts),
            "measurement": "GridFS length after BeautifulSoup.prettify(), joined by URL and UUID. No HTTP body lengths.",
            "sources": result,
            "overall": total,
        }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("corpus", type=Path)
    parser.add_argument("--host", required=True)
    parser.add_argument("--postgres-port", type=int, default=5432)
    parser.add_argument("--mongo-port", type=int, default=27017)
    parser.add_argument("--env", type=Path, default=Path(".env"))
    args = parser.parse_args()
    import psycopg2
    from pymongo import MongoClient

    settings = read_environment(args.env)
    stats = StoredHtmlStatistics(args.corpus)
    postgres = psycopg2.connect(
        host=args.host, port=args.postgres_port, dbname=settings.get("DATABASE_NAME", "robot_db"),
        user=settings["DATABASE_USERNAME"], password=settings["DATABASE_PASSWORD"], connect_timeout=15,
        options="-c statement_timeout=60000",
    )
    try:
        stats.match_pages(postgres)
    finally:
        postgres.close()
    with MongoClient(args.host, args.mongo_port, username=settings["MONGO_DB_USERNAME"],
                     password=settings["MONGO_DB_PASSWORD"], authSource="admin", directConnection=True,
                     serverSelectionTimeoutMS=15000, socketTimeoutMS=60000, tz_aware=True) as mongo:
        database = mongo[settings.get("MONGO_DB_RAW_DATA_DATABASE_NAME", "raw_html_content_db")]
        result = stats.measure(database["fs.files"])
    print(json.dumps(result, indent=2))
    return 0 if result["overall"]["matched"] == result["overall"]["documents"] else 2


if __name__ == "__main__":
    try:
        sys.exit(main())
    except Exception as error:
        print(f"Cannot measure stored pages ({type(error).__name__}). Check the data and connection.", file=sys.stderr)
        sys.exit(1)
