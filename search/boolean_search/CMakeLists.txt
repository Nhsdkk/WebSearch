add_library(boolean_search_core STATIC
    src/query.cpp
    src/query_parser.cpp
    src/query_lexer.cpp
    src/jump_catalog.cpp
    src/word_form_index.cpp
)
target_include_directories(boolean_search_core PUBLIC include)
target_link_libraries(boolean_search_core PUBLIC
    search_index search_lemmatization search_morphology search_common search_positional
)

add_library(boolean_search_cli STATIC src/cli.cpp)
target_include_directories(boolean_search_cli PUBLIC include)
target_link_libraries(boolean_search_cli PUBLIC search_ranking)
