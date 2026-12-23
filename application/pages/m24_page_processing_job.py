from dependency_injector.providers import Resource

from application.pages.page_processing_job import PageProcessingJob, PageProcessingJobConfig
from application.pages.processors.m24_page_processor import M24PageProcessor
from infrastructure import BaseDiContainer


class M24PageProcessingJobConfigProvider(BaseDiContainer):
    m24_page_processing_job_config = Resource(
        PageProcessingJobConfig,
        fail_timeout_seconds=BaseDiContainer.config.m24_page_processing_job_config.fail_timeout_seconds.as_float(),
        success_timeout_seconds=BaseDiContainer.config.m24_page_processing_job_config.success_timeout_seconds.as_float(),
        batch_size=BaseDiContainer.config.m24_page_processing_job_config.batch_size.as_int(),
    )


class M24PageProcessingJob(PageProcessingJob[M24PageProcessor]):
    @property
    def processor(self) -> M24PageProcessor:
        return self._page_processor
