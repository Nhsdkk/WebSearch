#!/bin/sh
set -eu

if [ -z "${SEARCH_INDEX:-}" ]; then
    if [ -e /inputs/corpus.bin ]; then
        SEARCH_INDEX=/inputs/corpus.bin
    else
        SEARCH_INDEX=data/demo.bin
    fi
fi

case "$SEARCH_INDEX" in
    /inputs/*) TOKENIZER_CORPUS=${TOKENIZER_CORPUS:-/inputs/corpus.tsv} ;;
    *) TOKENIZER_CORPUS=${TOKENIZER_CORPUS:-data/demo.tsv} ;;
esac
export SEARCH_INDEX TOKENIZER_CORPUS

echo "Starting search with index $SEARCH_INDEX and tokenizer corpus $TOKENIZER_CORPUS"
exec /app/build/bin/app -c /app/service/static_config.yaml "$@"
