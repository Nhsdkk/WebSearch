import re

from bs4 import BeautifulSoup
from sqlalchemy import ColumnElement, func

from application.pages.processors.article_content import extract_article_text, extract_article_title
from application.pages.processors.page_processor import PageProcessor, ProcessedPageDto
from models import Page


class PortNewsPageProcessor(PageProcessor):
    # Legacy comments in otherwise UTF-8 pages confuse encoding detection.
    HTML_ENCODING = "utf-8"
    PORTNEWS_URL_PREFIX = 'https://portnews.ru'
    BODY_SELECTOR = 'article [itemprop="articleBody"], article .rtf'

    @classmethod
    def page_filter(cls) -> ColumnElement[bool]:
        return func.lower(Page.url).startswith(cls.PORTNEWS_URL_PREFIX + "/", autoescape=True)

    def _process_page_content(self, html_content: BeautifulSoup, page: Page) -> ProcessedPageDto:
        title = extract_article_title(html_content)
        body = html_content.select_one(self.BODY_SELECTOR)
        if not title or body is None:
            raise ValueError(f"Missing headline or article body for {page.url}")

        text = extract_article_text(body)
        if text.endswith(">>>>"):
            text = re.split(r"\s+Ссылк[аи]\s+по\s+теме\s*:", text, maxsplit=1, flags=re.I)[0]
            text = text.removesuffix(">>>>").rstrip()
        return ProcessedPageDto(
            page_id=page.id,
            title=title,
            text_content=text,
            full_page_content=html_content,
        )
