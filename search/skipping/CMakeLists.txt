add_library(search_skipping STATIC src/skip_table.cpp src/posting_intersection.cpp)
target_include_directories(search_skipping PUBLIC include)
