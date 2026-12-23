find_package(Python3 REQUIRED COMPONENTS Interpreter)
find_program(SEARCH_TEST_NODE node)

# CTest reserves the build target "test".
add_executable(tests
    test_analysis.cpp
    test_cli.cpp
    test_compression_ranking.cpp
    test_corpus_reader.cpp
    test_export_corpus.cpp
    test_index_format.cpp
    test_phrase_jumps.cpp
    test_search.cpp
    test_stemming.cpp
    test_tokenization_benchmark.cpp
)
target_link_libraries(tests PRIVATE boolean_search_cli GTest::gtest_main)
target_include_directories(tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_definitions(tests PRIVATE
    SEARCH_RUSSIAN_REFERENCE="${CMAKE_CURRENT_SOURCE_DIR}/data/russian-reference.tsv"
    SEARCH_TEST_PYTHON="${Python3_EXECUTABLE}"
    SEARCH_EXPORT_PROBE="${CMAKE_CURRENT_SOURCE_DIR}/export_probe.py"
)

if(SEARCH_TEST_NODE)
    target_sources(tests PRIVATE test_frontend.cpp)
    target_compile_definitions(tests PRIVATE
        SEARCH_TEST_NODE="${SEARCH_TEST_NODE}"
        SEARCH_FRONTEND_PROBE="${CMAKE_CURRENT_SOURCE_DIR}/frontend_probe.js"
        SEARCH_FRONTEND_HTML="${PROJECT_SOURCE_DIR}/service/frontend/index.html"
    )
endif()
if(TARGET app)
    target_sources(tests PRIVATE test_index_store.cpp)
    target_link_libraries(tests PRIVATE search_index_store)
else()
    target_link_libraries(tests PRIVATE search_analysis)
endif()

gtest_add_tests(TARGET tests TEST_LIST unit_tests)
set_tests_properties(${unit_tests} PROPERTIES TIMEOUT 30)
