# Отчёт по поисковой системе WebSearch

[Открыть отчёт в PDF](reports/output/pdf/all-reports.pdf) · [Редактировать LaTeX](reports/latex/all-reports.tex) · [Инструкция по сборке](reports/latex/README.md)

В документе один титульный лист, оглавление, 14 глав и общие приложения.
В каждой главе приведены метод, журнал работы, план тестирования, результаты и выводы.

| Глава | Страница PDF | Исходный текст |
|---|---:|---|
| Добыча корпуса. Анализ источников | [5](reports/output/pdf/all-reports.pdf#page=5) | [sections/lr1-source-analysis.tex](reports/latex/sections/lr1-source-analysis.tex) |
| Добыча корпуса. Поисковый робот на Python | [8](reports/output/pdf/all-reports.pdf#page=8) | [sections/lr1-crawler.tex](reports/latex/sections/lr1-crawler.tex) |
| ЛР1. Токенизация | [11](reports/output/pdf/all-reports.pdf#page=11) | [sections/lr1-tokenizer.tex](reports/latex/sections/lr1-tokenizer.tex) |
| ЛР3. Булев индекс | [14](reports/output/pdf/all-reports.pdf#page=14) | [sections/lr3-indexer.tex](reports/latex/sections/lr3-indexer.tex) |
| ЛР4. Булев поиск | [18](reports/output/pdf/all-reports.pdf#page=18) | [sections/lr4-boolean-search.tex](reports/latex/sections/lr4-boolean-search.tex) |
| Закон Ципфа | [21](reports/output/pdf/all-reports.pdf#page=21) | [sections/zipf.tex](reports/latex/sections/zipf.tex) |
| ЛР3. Стемминг | [24](reports/output/pdf/all-reports.pdf#page=24) | [sections/lr3-morphology.tex](reports/latex/sections/lr3-morphology.tex) |
| ЛР3. Словарная лемматизация | [29](reports/output/pdf/all-reports.pdf#page=29) | [sections/lr3-lemmatization.tex](reports/latex/sections/lr3-lemmatization.tex) |
| ЛР5. Поиск цитат и координатный индекс | [35](reports/output/pdf/all-reports.pdf#page=35) | [sections/lr5-positional.tex](reports/latex/sections/lr5-positional.tex) |
| ЛР6. Сжатие координатных блоков | [38](reports/output/pdf/all-reports.pdf#page=38) | [sections/lr6-compression.tex](reports/latex/sections/lr6-compression.tex) |
| ЛР7. Ускорение: прыжки по индексу | [42](reports/output/pdf/all-reports.pdf#page=42) | [sections/lr7-jumps.tex](reports/latex/sections/lr7-jumps.tex) |
| ЛР8. Ранжирование TF-IDF | [45](reports/output/pdf/all-reports.pdf#page=45) | [sections/lr8-tfidf.tex](reports/latex/sections/lr8-tfidf.tex) |
| Юнит-тесты поисковой системы | [50](reports/output/pdf/all-reports.pdf#page=50) | [sections/unit-tests.tex](reports/latex/sections/unit-tests.tex) |
| Интеграционные тесты пользовательских сценариев | [53](reports/output/pdf/all-reports.pdf#page=53) | [sections/integration-tests.tex](reports/latex/sections/integration-tests.tex) |
| Приложения: исходники, запуск и протоколы | [57](reports/output/pdf/all-reports.pdf#page=57) | [attachments.tex](reports/latex/attachments.tex) |

## Материалы для воспроизведения

- [Расчёт статистики корпуса в Jupyter](../1.ipynb)
- [Запуск поискового робота](reports/crawler.md)
- [Спецификация BIDX](FORMAT.md)
- [Сборка приложения и запуск GoogleTest](scripts/reproduce.sh)

Для нового прогона выполните `bash search/scripts/reproduce.sh` из корня проекта.
Скрипт выведет путь к локальному каталогу `results/`. В `test-cases.tsv` записан статус
каждого теста, в `summary.json` — итоги. Журналы и дампы в Git не хранятся.
