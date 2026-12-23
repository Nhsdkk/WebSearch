import re

from application.sitemap.url_filters.url_filter import UrlFilter


class KorabelContentPageFilter(UrlFilter):
    KORABEL_URL_PREFIX = 'https://www.korabel.ru'
    URL_PATTERN = r"^https?://(www\.)?korabel\.ru/news/comments/[^/?#]+\.html$"

    @classmethod
    def can_apply(cls, url: str) -> bool:
        return url.lower().startswith(cls.KORABEL_URL_PREFIX + "/")

    def filter(self, url: str) -> bool:
        return re.fullmatch(self.URL_PATTERN, url) is not None
