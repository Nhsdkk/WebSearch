from copy import copy

from bs4 import BeautifulSoup
from sqlalchemy import ColumnElement, func

from application.pages.processors.page_processor import PageProcessor, ProcessedPageDto
from models import Page


class M24PageProcessor(PageProcessor):
    M24_URL_PREFIX = "https://www.m24.ru"
    NON_ARTICLE_CLASSES = (
        "b-material-incut", "b-material-incut-m-image", "b-material-incut-l",
        "b-material-incut-themes-links", "b-material-author-and-themes",
        "b-material__tags", "b-material-incut-expert__expert",
    )

    @classmethod
    def page_filter(cls) -> ColumnElement[bool]:
        return func.lower(Page.url).startswith(cls.M24_URL_PREFIX + "/", autoescape=True)

    def _process_page_content(self, html_content: BeautifulSoup, page: Page) -> ProcessedPageDto:
        page_content = self.__get_text_content(html_content)
        page_title = self.__get_page_title(html_content)

        return ProcessedPageDto(
            page_id=page.id,
            title=page_title,
            text_content=page_content,
            full_page_content=html_content,
        )

    @classmethod
    def __get_text_content(cls, html_content: BeautifulSoup) -> str:
        body = html_content.select_one("div.b-material-body")
        if body is None:
            raise ValueError("M24 article body was not found")

        paragraphs = []
        for paragraph in body.find_all("p"):
            if paragraph.find_parent(class_=cls.NON_ARTICLE_CLASSES) or paragraph.find_parent(["figure", "aside"]):
                continue
                
            if paragraph.find("br"):
                paragraph = copy(paragraph)
                for line_break in paragraph.find_all("br"):
                    line_break.replace_with(" ")

            paragraphs.append(paragraph.get_text().strip())
        content = "\n".join(paragraph for paragraph in paragraphs if paragraph)
        
        if not content:
            raise ValueError("M24 article body contains no text paragraphs")
        
        return content

    @staticmethod
    def __get_page_title(html_content: BeautifulSoup) -> str:
        meta = html_content.select_one('meta[property="og:title"][content]')
        if meta and meta["content"].strip():
            return meta["content"].strip()
        
        heading = html_content.find("h1")
        if heading and heading.get_text(strip=True):
            return heading.get_text().strip()

        raise ValueError("M24 article title was not found")
