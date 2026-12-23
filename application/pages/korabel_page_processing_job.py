from dependency_injector.providers import Resource

from application.pages.page_processing_job import PageProcessingJob, PageProcessingJobConfig
from application.pages.processors.korabel_page_processor import KorabelPageProcessor
from infrastructure import BaseDiContainer


class KorabelPageProcessingJobConfigProvider(BaseDiContainer):
    korabel_page_processing_job_config = Resource(
        PageProcessingJobConfig,
        fail_timeout_seconds=BaseDiContainer.config.korabel_page_processing_job_config.fail_timeout_seconds.as_float(),
        success_timeout_seconds=BaseDiContainer.config.korabel_page_processing_job_config.success_timeout_seconds.as_float(),
        batch_size=BaseDiContainer.config.korabel_page_processing_job_config.batch_size.as_int(),
    )


class KorabelPageProcessingJob(PageProcessingJob[KorabelPageProcessor]):
    @property
    def processor(self) -> KorabelPageProcessor:
        return self._page_processor
