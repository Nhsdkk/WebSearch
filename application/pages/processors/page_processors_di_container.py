from dependency_injector.providers import Factory

from application.pages.processors.izvestia_page_processor import IzvestiaPageProcessor
from application.pages.processors.m24_page_processor import M24PageProcessor
from application.pages.processors.korabel_page_processor import KorabelPageProcessor
from application.pages.processors.portnews_page_processor import PortNewsPageProcessor
from application.pages.processors.ria_page_processor import RiaPageProcessor
from infrastructure import BaseDiContainer
from infrastructure.infrastructure_injector import InfrastructureDiContainer


class PageProcessorsDiContainer(BaseDiContainer):
    izvestia_page_processor = Factory(IzvestiaPageProcessor, http_client=InfrastructureDiContainer.http_client)
    ria_page_processor = Factory(RiaPageProcessor, http_client=InfrastructureDiContainer.http_client)
    m24_page_processor = Factory(M24PageProcessor, http_client=InfrastructureDiContainer.http_client)
    korabel_page_processor = Factory(KorabelPageProcessor, http_client=InfrastructureDiContainer.http_client)
    portnews_page_processor = Factory(PortNewsPageProcessor, http_client=InfrastructureDiContainer.http_client)
