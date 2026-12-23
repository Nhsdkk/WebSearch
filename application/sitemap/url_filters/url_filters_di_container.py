from dependency_injector.providers import List, Factory

from application.sitemap.url_filters.url_filter import IzvestiaContentPageFilter, M24ContentPageFilter
from application.sitemap.url_filters.korabel_content_page_filter import KorabelContentPageFilter
from application.sitemap.url_filters.portnews_content_page_filter import PortNewsContentPageFilter
from infrastructure import BaseDiContainer


class UrlFiltersDiContainer(BaseDiContainer):
    url_filters = List(
        Factory(IzvestiaContentPageFilter),
        Factory(M24ContentPageFilter),
        Factory(KorabelContentPageFilter),
        Factory(PortNewsContentPageFilter)
    )
