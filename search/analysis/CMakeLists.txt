add_library(search_analysis STATIC
    src/zipf_analysis.cpp
    src/search_quality.cpp
    src/compression_benchmark.cpp
    src/jump_benchmark.cpp
)
target_include_directories(search_analysis PUBLIC include)
target_link_libraries(search_analysis PUBLIC boolean_search_core search_common)
