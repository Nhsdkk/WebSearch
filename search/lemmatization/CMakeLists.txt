set(SEARCH_LEMMA_DICTIONARY "${CMAKE_CURRENT_SOURCE_DIR}/data/unimorph-rus.tsv"
    CACHE FILEPATH "UniMorph Russian lemma/wordform/features TSV")
if(NOT EXISTS "${SEARCH_LEMMA_DICTIONARY}")
    message(FATAL_ERROR "Russian lemma dictionary not found: ${SEARCH_LEMMA_DICTIONARY}")
endif()

set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${SEARCH_LEMMA_DICTIONARY}" "${CMAKE_CURRENT_SOURCE_DIR}/data/supplement.tsv")
file(SHA256 "${SEARCH_LEMMA_DICTIONARY}" lemma_dictionary_sha256)
file(SHA256 "${CMAKE_CURRENT_SOURCE_DIR}/data/supplement.tsv" lemma_supplement_sha256)
string(SHA256 lemma_fingerprint "${lemma_dictionary_sha256}:${lemma_supplement_sha256}")

add_library(search_lemmatization STATIC src/lemma_dictionary.cpp src/russian_lemmatizer.cpp)
target_include_directories(search_lemmatization PUBLIC include)
target_link_libraries(search_lemmatization PRIVATE search_common utf8proc::utf8proc)
target_compile_definitions(search_lemmatization PRIVATE
    SEARCH_LEMMA_FINGERPRINT="${lemma_fingerprint}"
    SEARCH_LEMMA_DICTIONARY="${SEARCH_LEMMA_DICTIONARY}"
    SEARCH_LEMMA_SUPPLEMENT="${CMAKE_CURRENT_SOURCE_DIR}/data/supplement.tsv")
