#!/usr/bin/env bash
# Build the single WebSearch laboratory report.
set -euo pipefail
source_dir=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
output_dir=${1:-"$source_dir/../output/pdf"}
mkdir -p "$output_dir"
output_dir=$(cd "$output_dir" && pwd)
log_dir="$source_dir/results/pdf-build"
mkdir -p "$log_dir"
tex=${XELATEX:-$(command -v xelatex || true)}
[[ -x "$tex" ]] || { echo "XeLaTeX is required; set XELATEX if it is not on PATH" >&2; exit 1; }
command -v python3 >/dev/null || { echo "Python 3 is required for metric tables" >&2; exit 1; }
work=$(mktemp -d "${TMPDIR:-/tmp}/websearch-latex.XXXXXX")
export XDG_CACHE_HOME=${XDG_CACHE_HOME:-"$work/cache"}
mkdir -p "$XDG_CACHE_HOME"
cleanup() { rm -rf "$work"; }
trap cleanup EXIT
cd "$source_dir"
python3 quality_metrics.py > "$log_dir/quality-metrics-build.txt"
echo "Building all-reports.pdf"
for ((pass=1; pass<=3; pass++)); do
    if ! "$tex" -interaction=nonstopmode -halt-on-error -file-line-error \
        -output-directory="$work" all-reports.tex > "$work/console.txt" 2>&1; then
        cp "$work/console.txt" "$log_dir/all-reports.error.txt"
        tail -40 "$work/console.txt" >&2
        exit 1
    fi
done
cp "$work/all-reports.pdf" "$output_dir/all-reports.pdf"
cp "$work/all-reports.log" "$log_dir/all-reports.log"
