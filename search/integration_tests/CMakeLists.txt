find_package(CURL REQUIRED)
include(GoogleTest)

add_library(integration_support STATIC
  src/workspace.cpp
  src/process_runner.cpp
  src/http_client.cpp
  src/service_runner.cpp
  src/corpus_fixture.cpp
  src/assertions.cpp
)
target_include_directories(integration_support PUBLIC include)
target_link_libraries(integration_support PUBLIC GTest::gtest userver::universal CURL::libcurl)
target_compile_definitions(integration_support PUBLIC
  SEARCH_INDEXER_EXECUTABLE="$<TARGET_FILE:boolean_index>"
  SEARCH_CLI_EXECUTABLE="$<TARGET_FILE:boolean_search>"
  SEARCH_SERVICE_EXECUTABLE="$<TARGET_FILE:search_service>"
  SEARCH_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
  SEARCH_IT_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
  SEARCH_IT_ARTIFACTS="${PROJECT_BINARY_DIR}/integration-artifacts"
)
target_compile_options(integration_support PRIVATE -Wall -Wextra -Wpedantic)
add_dependencies(integration_support boolean_index boolean_search search_service)

# Retain the original HTTP contract tests and their GoogleTest names.
add_executable(test_web_api tests/test_web_api.cpp)
target_link_libraries(test_web_api PRIVATE integration_support search_index GTest::gtest_main)
gtest_discover_tests(test_web_api PROPERTIES LABELS "integration\\;http" TIMEOUT 45)

add_executable(test_cli_workflows tests/test_cli_workflows.cpp)
target_link_libraries(test_cli_workflows PRIVATE integration_support GTest::gtest_main)
gtest_discover_tests(test_cli_workflows PROPERTIES LABELS "integration\\;cli" TIMEOUT 60)

add_executable(test_http_workflows
  tests/test_search_workflows.cpp
  tests/test_index_lifecycle.cpp
  tests/test_analysis_workflows.cpp
)
target_link_libraries(test_http_workflows PRIVATE integration_support GTest::gtest_main)
gtest_discover_tests(test_http_workflows PROPERTIES LABELS "integration\\;http" TIMEOUT 90)
