add_library(search_compression STATIC src/posting_codec.cpp)
target_include_directories(search_compression PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_features(search_compression PUBLIC cxx_std_20)
target_compile_options(search_compression PRIVATE -Wall -Wextra -Wpedantic)
