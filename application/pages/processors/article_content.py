from copy import copy

from bs4 import BeautifulSoup, Tag


def extract_article_title(document: BeautifulSoup) -> str:
    heading = document.find("h1")
    if heading:
        title = heading.get_text(" ", strip=True)
        if title:
            return title
    meta = document.select_one('meta[property="og:title"][content]')
    return meta.get("content", "").strip() if meta else ""


def extract_article_text(body: Tag) -> str:
    # Preserve the original DOM for GridFS.
    content = copy(body)
    for tag in content.select(
        "script, style, noscript, nav, aside, .kbn_about, a[rel~=sponsored]"
    ):
        tag.decompose()
    return content.get_text(" ", strip=True)
