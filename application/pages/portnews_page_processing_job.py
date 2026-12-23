from dependency_injector.providers import Resource

from application.pages.page_processing_job import PageProcessingJob, PageProcessingJobConfig
from application.pages.processors.portnews_page_processor import PortNewsPageProcessor
from infrastructure import BaseDiContainer


class PortNewsPageProcessingJobConfigProvider(BaseDiContainer):
    portnews_page_processing_job_config = Resource(
        PageProcessingJobConfig,
        fail_timeout_seconds=BaseDiContainer.config.portnews_page_processing_job_config.fail_timeout_seconds.as_float(),
        success_timeout_seconds=BaseDiContainer.config.portnews_page_processing_job_config.success_timeout_seconds.as_float(),
        batch_size=BaseDiContainer.config.portnews_page_processing_job_config.batch_size.as_int(),
    )


class PortNewsPageProcessingJob(PageProcessingJob[PortNewsPageProcessor]):
    @property
    def processor(self) -> PortNewsPageProcessor:
        return self._page_processor
