from dependency_injector.providers import Callable, ConfigurationOption, Factory, List, Singleton

from application.auth import BasicAuth
from application.health.health_di_container import HealthDiContainer
from application.pages.pages_di_container import PagesDiContainer
from application.sitemap import SitemapDiContainer
from application.sources.sources_di_container import SourcesDiContainer
from infrastructure import BackgroundWorkerBase, WorkerManager
from infrastructure.di.base_di_container import BaseDiContainer


def _create_jobs(factory: Factory, config: dict) -> list[BackgroundWorkerBase]:
    worker_count = config.get("worker_count", 1)
    if type(worker_count) is not int or worker_count < 0:
        name = factory.provides.__name__
        raise ValueError(f"{name}: worker_count must be a non-negative integer, got {worker_count!r}")
    return [factory() for _ in range(worker_count)]


def _processing_jobs(factory: Factory, config: ConfigurationOption) -> Callable:
    return Callable(_create_jobs, factory.provider, config)


def _create_worker_manager(*groups: list[BackgroundWorkerBase]) -> WorkerManager:
    return WorkerManager(workers=[worker for group in groups for worker in group])


class ApplicationDiContainer(SitemapDiContainer, SourcesDiContainer, PagesDiContainer, HealthDiContainer):
    config = BaseDiContainer.config

    basic_auth = Singleton(
        BasicAuth,
        username=config.basic_auth_config.username,
        password=config.basic_auth_config.password,
    )

    worker_manager = Singleton(
        _create_worker_manager,
        List(SourcesDiContainer.outdated_source_processing_scheduler),
        _processing_jobs(SitemapDiContainer.global_sitemap_processing_job, config.global_sitemap_processing_job_config),
        _processing_jobs(SitemapDiContainer.local_sitemap_processing_job, config.local_sitemap_processing_job_config),
        List(PagesDiContainer.outdated_page_processing_scheduler),
        _processing_jobs(PagesDiContainer.ria_page_processing_job, config.ria_page_processing_job_config),
        _processing_jobs(PagesDiContainer.izvestia_page_processing_job, config.izvestia_page_processing_job_config),
        _processing_jobs(PagesDiContainer.m24_page_processing_job, config.m24_page_processing_job_config),
        _processing_jobs(PagesDiContainer.korabel_page_processing_job, config.korabel_page_processing_job_config),
        _processing_jobs(PagesDiContainer.portnews_page_processing_job, config.portnews_page_processing_job_config),
    )
