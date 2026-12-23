import uuid
from abc import abstractmethod
from dataclasses import dataclass
from datetime import datetime
from typing import Optional

from bs4 import BeautifulSoup
from sqlalchemy import ColumnElement

from infrastructure import LogProducer
from infrastructure.http import HttpClient
from models import Page

@dataclass
class ProcessedPageDto:
    page_id: uuid.UUID
    title: str
    text_content: str
    full_page_content: BeautifulSoup

    def validate(self) -> None:
        if not self.title or not self.title.strip():
            raise ValueError(f"Empty page title extracted for page {self.page_id}")

        if not self.text_content or not self.text_content.strip():
            raise ValueError(f"Empty page content extracted for page {self.page_id}")
    
    @property
    def content_size_in_kbytes(self) -> int:
        return len(self.text_content.encode('utf-8')) // 1024

class PageProcessor(LogProducer):
    HTML_ENCODING: str | None = None

    def __init__(self, http_client: HttpClient) -> None:
        super().__init__()
        self._http_client = http_client

    @classmethod
    @abstractmethod
    def page_filter(cls) -> ColumnElement[bool]:
        pass
    
    @abstractmethod
    def _process_page_content(self, html_content: BeautifulSoup, page: Page) -> ProcessedPageDto:
        pass
        
    def _retrieve_page_content(self, page: Page) -> Optional[BeautifulSoup]:
        self._logger.info("Attempting to retrieve page %s content...", page.url)
        
        reference_time = datetime.strftime(page.last_task_processed_at,"%a %d %b %Y %H:%M:%S %z") if page.last_task_processed_at is not None else None
        headers = {'If-Modified-Since': reference_time} if reference_time is not None else None
        
        response = self._http_client.get(page.url, headers=headers)
        if response.status_code == 304:
            self._logger.warning(
                "Page %s has not been modified since %s. Returning...",
                page.url,
                reference_time,
            )

            return None
        
        if response.status_code >= 300:
            raise Exception(f"Failed to retrieve page {page.url} content as server returned status code {response.status_code}")
        
        if self.HTML_ENCODING:
            return BeautifulSoup(response.content.decode(self.HTML_ENCODING, errors="replace"), "html.parser")
        return BeautifulSoup(response.content, "html.parser")
        
        
    def try_process_page(self, page: Page) -> Optional[ProcessedPageDto]:
        html_content = self._retrieve_page_content(page)
        
        if html_content is None:
            return None
        
        return self._process_page_content(html_content, page)
