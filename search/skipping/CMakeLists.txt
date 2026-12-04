add_library(search_skipping STATIC src/skip_table.cpp src/posting_intersection.cpp)
target_include_directories(search_skipping PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_features(search_skipping PUBLIC cxx_std_20)
target_compile_options(search_skipping PRIVATE -Wall -Wextra -Wpedantic)
