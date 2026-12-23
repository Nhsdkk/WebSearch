add_library(search_index_store STATIC src/index_store.cpp)
target_include_directories(search_index_store PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(search_index_store PUBLIC search_ranking search_analysis PRIVATE userver::universal)

add_executable(app
    src/main.cpp
    src/search_index.cpp
    src/handlers.cpp
    src/zipf_handler.cpp
    src/quality_handler.cpp
    src/compression_handler.cpp
    src/jump_handler.cpp
    src/quality_dataset.cpp
)
target_link_libraries(app PRIVATE search_index_store userver::core)
