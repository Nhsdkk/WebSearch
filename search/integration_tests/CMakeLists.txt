find_package(CURL REQUIRED)

target_sources(tests PRIVATE
    src/workspace.cpp
    src/process_runner.cpp
    src/http_client.cpp
    src/service_runner.cpp
    src/corpus_fixture.cpp
    src/assertions.cpp
)
target_include_directories(tests PRIVATE include)
target_link_libraries(tests PRIVATE userver::universal CURL::libcurl)
target_compile_definitions(tests PRIVATE
    SEARCH_CLI_EXECUTABLE="$<TARGET_FILE:cli>"
    SEARCH_SERVICE_EXECUTABLE="$<TARGET_FILE:app>"
    SEARCH_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
    SEARCH_IT_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
    SEARCH_IT_ARTIFACTS="${PROJECT_BINARY_DIR}/integration-artifacts"
)
add_dependencies(tests cli app)

# Register each case separately while keeping one GoogleTest executable.
function(add_integration_cases label timeout)
    target_sources(tests PRIVATE ${ARGN})
    gtest_add_tests(TARGET tests SOURCES ${ARGN} TEST_LIST cases)
    set_tests_properties(${cases} PROPERTIES LABELS "integration;${label}" TIMEOUT ${timeout})
endfunction()

add_integration_cases(cli 60 tests/test_cli_workflows.cpp)
add_integration_cases(http 45 tests/test_web_api.cpp)
add_integration_cases(http 90
    tests/test_search_workflows.cpp
    tests/test_index_lifecycle.cpp
    tests/test_analysis_workflows.cpp
    tests/test_lemmatization_workflows.cpp
)
