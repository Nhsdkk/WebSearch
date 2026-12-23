#!/usr/bin/env bash
# Fresh builds, GoogleTest execution, machine reports and small CLI demonstration dumps.
set -euo pipefail

search_root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
jobs=${SEARCH_TEST_JOBS:-4}
core_only=0
prefix=""
output=""
extra_args=(-DCMAKE_EXPORT_COMPILE_COMMANDS=ON)

usage() {
    cat <<'HELP'
Usage: scripts/reproduce.sh [--core-only] [--jobs N] [--prefix CMAKE_PREFIX_PATH]
                            [--output NEW_DIRECTORY] [--cmake-arg ARG]...
Default: build and test native userver and core-only configurations in fresh directories.
Environment: CMAKE, CTEST and CXX select executables; SEARCH_TEST_JOBS defaults to 4.
HELP
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        --core-only) core_only=1; shift ;;
        --jobs|--prefix|--output|--cmake-arg)
            [[ $# -ge 2 && -n "$2" ]] || { usage >&2; exit 2; }
            case "$1" in
                --jobs) jobs=$2 ;;
                --prefix) prefix=$2 ;;
                --output) output=$2 ;;
                --cmake-arg) extra_args+=("$2") ;;
            esac
            shift 2 ;;
        --help|-h) usage; exit 0 ;;
        *) usage >&2; exit 2 ;;
    esac
done
[[ "$jobs" =~ ^[1-9][0-9]*$ ]] || { echo "Jobs must be positive" >&2; exit 2; }

cmake_bin=${CMAKE:-$(command -v cmake || true)}
if [[ -z "$cmake_bin" ]]; then
    for candidate in \
        "$HOME/Applications/CLion.app/Contents/plugins/cmake/bin/cmake/mac/aarch64/bin/cmake" \
        "/Applications/CLion.app/Contents/plugins/cmake/bin/cmake/mac/aarch64/bin/cmake"; do
        if [[ -x "$candidate" ]]; then cmake_bin=$candidate; break; fi
    done
fi
[[ -x "$cmake_bin" ]] || { echo "Install CMake >= 3.21 or set CMAKE" >&2; exit 1; }
ctest_bin=${CTEST:-$(dirname "$cmake_bin")/ctest}
[[ -x "$ctest_bin" ]] || { echo "Set CTEST to the CTest executable" >&2; exit 1; }
command -v python3 >/dev/null || { echo "Python 3 is required" >&2; exit 1; }
command -v node >/dev/null || { echo "Node.js is required for the frontend GoogleTest" >&2; exit 1; }

if [[ -z "$prefix" && -d "$search_root/build-userver/install" ]]; then
    prefix="$search_root/build-userver/install"
    [[ ! -d /opt/homebrew ]] || prefix="$prefix;/opt/homebrew"
fi
if [[ -z "$output" ]]; then
    output="$search_root/build-submission/$(date -u +%Y%m%dT%H%M%SZ)-$$"
fi
[[ ! -e "$output" ]] || { echo "Output directory must not exist: $output" >&2; exit 2; }
mkdir -p "$output/results"
output=$(cd "$output" && pwd)
results="$output/results"

finish() {
    local code=$?
    trap - EXIT
    python3 - "$results" "$code" <<'PY'
import csv
import json
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

destination = Path(sys.argv[1])
summary = {"exit_code": int(sys.argv[2]), "profiles": {}}
with (destination / "test-cases.tsv").open("w", newline="") as output:
    writer = csv.writer(output, delimiter="\t")
    writer.writerow(["profile", "testcase", "status", "seconds"])
    for profile in ("native", "core"):
        path = destination / (profile + ".xml")
        if not path.exists():
            continue
        root = ET.parse(path).getroot()
        cases = list(root.iter("testcase"))
        summary["profiles"][profile] = {key: root.attrib.get(key) for key in ("tests", "failures", "skipped")}
        for case in cases:
            failed = case.find("failure") is not None or case.find("error") is not None
            status = "failed" if failed else "passed"
            if case.find("skipped") is not None:
                status = "skipped"
            writer.writerow([profile, case.attrib["name"], status, case.attrib.get("time", "")])
(destination / "summary.json").write_text(json.dumps(summary, indent=2) + "\n")
PY
    echo "Results: $results"
    exit "$code"
}
trap finish EXIT

{
    "$cmake_bin" --version
    "$ctest_bin" --version
    python3 --version
    node --version
    uname -sm
} > "$results/environment.txt" 2>&1

run_profile() {
    local profile=$1
    local web=$2
    local integration=$3
    local build_type=$4
    local build="$output/$profile"
    local args=(-S "$search_root" -B "$build" -DCMAKE_BUILD_TYPE="$build_type"
        -DBUILD_TESTING=ON -DSEARCH_BUILD_WEB="$web" -DSEARCH_BUILD_INTEGRATION_TESTS="$integration"
        -DUSERVER_FEATURE_TESTSUITE=OFF)
    [[ -z "$prefix" ]] || args+=(-DCMAKE_PREFIX_PATH="$prefix")
    echo "=== Configure $profile (fresh directory) ==="
    "$cmake_bin" "${args[@]}" "${extra_args[@]}" 2>&1 | tee "$results/configure-$profile.txt"
    "$cmake_bin" --build "$build" --parallel "$jobs" 2>&1 | tee "$results/build-$profile.txt"
    "$ctest_bin" --test-dir "$build" --show-only=json-v1 > "$results/tests-$profile.json"
    "$ctest_bin" --test-dir "$build" --parallel "$jobs" --output-on-failure \
        --output-junit "$results/$profile.xml" 2>&1 | tee "$results/$profile.txt"
}

if [[ "$core_only" -eq 0 ]]; then
    run_profile native ON ON RelWithDebInfo
fi
run_profile core OFF OFF Debug

cli="$output/core/bin/cli"
demo="$output/core/demo.bin"
"$cli" index "$search_root/data/demo.tsv" "$demo" > "$results/demo-index-metrics.json"
printf '%s\n' 'москва' '«красный автомобиль»' '!неизвестныйтерм' > "$results/demo-queries.txt"
for mode in exact stem lemma; do
    "$cli" search "$demo" --mode "$mode" \
        < "$results/demo-queries.txt" > "$results/demo-search-$mode.jsonl"
done
"$cli" search "$demo" --syntax boolean --mode exact --output "$results/demo-boolean.jsonl" \
    < "$search_root/data/queries.txt"
"$cli" tokenize "$search_root/data/demo.tsv" --repetitions 1 > "$results/demo-tokenization.tsv"
"$cli" zipf "$demo" --table "$results/demo-ranks.tsv" > "$results/demo-zipf.json"
"$cli" compression "$demo" --repetitions 1 > "$results/demo-compression.tsv" 2> "$results/demo-compression.txt"

printf 'q1\tавтомобилями\nq2\tжелтый\n' > "$results/demo-forms.tsv"
"$cli" study "$demo" "$results/demo-forms.tsv" > "$results/demo-study.tsv"
printf '%s\n' 'красный && автомобиль' > "$results/demo-train.txt"
printf '%s\n' 'жёлтый && автомобиль' > "$results/demo-test.txt"
"$cli" jumps "$demo" "$results/demo-train.txt" "$results/demo-test.txt" --repetitions 1 > "$results/demo-jumps.tsv"
