import re

from application.sitemap.url_filters.url_filter import UrlFilter


class PortNewsContentPageFilter(UrlFilter):
    PORTNEWS_URL_PREFIX = 'https://portnews.ru'
    URL_PATTERN = r"^https?://(www\.)?portnews\.ru/news/[0-9]+/$"

    @classmethod
    def can_apply(cls, url: str) -> bool:
        return url.lower().startswith(cls.PORTNEWS_URL_PREFIX + "/")

    def filter(self, url: str) -> bool:
        return re.fullmatch(self.URL_PATTERN, url) is not None
