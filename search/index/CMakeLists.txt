# Corpus processing and binary index storage, independent of Boolean search.
add_library(search_index STATIC
    src/index.cpp
    src/tokenizer.cpp
    src/corpus_reader.cpp
    src/tokenization_benchmark.cpp
    src/indexer.cpp
    src/index_format.cpp
    src/index_saver.cpp
    src/index_loader.cpp
)
target_include_directories(search_index PUBLIC include)
target_link_libraries(search_index PUBLIC search_compression search_skipping PRIVATE utf8proc::utf8proc)
