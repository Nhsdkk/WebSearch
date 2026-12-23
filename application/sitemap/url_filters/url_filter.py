from pathlib import Path
import re
from urllib import parse
from abc import ABC, abstractmethod, abstractclassmethod

from infrastructure import LogProducer


class UrlFilter(LogProducer, ABC):
    @abstractclassmethod
    def can_apply(cls, url: str) -> bool:
        pass
    
    @abstractmethod
    def filter(self, url: str) -> bool:
        pass
    
class IzvestiaContentPageFilter(UrlFilter):
    IZVESTIA_URL_PREFIX = 'https://iz.ru'
    
    @classmethod
    def can_apply(cls, url: str) -> bool:
        return url.lower().startswith(cls.IZVESTIA_URL_PREFIX)
    
    def filter(self, url: str) -> bool:
        path = Path(parse.urlparse(url).path).parts[1:]
        filter_result = "video" not in path
        
        self._logger.info(f"Filtering url {url}. Filter result: {filter_result}")

        return filter_result


class M24ContentPageFilter(UrlFilter):
    @classmethod
    def can_apply(cls, url: str) -> bool:
        return parse.urlsplit(url).hostname == "www.m24.ru"

    def filter(self, url: str) -> bool:
        return re.fullmatch(r"https://www\.m24\.ru/(?:news|articles)/[0-9]{8}/[0-9]+", url) is not None
