#!/usr/bin/env bash
set -euo pipefail

if (( $# < 5 )); then
    echo "Usage: $0 TABLE_DIR OUTPUT_DIR REPETITIONS THREADS LABEL=BINARY [LABEL=BINARY ...]" >&2
    echo "THREADS is a comma-separated list, for example 1,4." >&2
    exit 2
fi

table_dir=$1
output_dir=$2
repetitions=$3
IFS=, read -r -a threads <<< "$4"
shift 4
if [[ ! $repetitions =~ ^[1-9][0-9]*$ || ${#threads[@]} == 0 ]]; then
    echo 'Specify a positive repetition count and at least one thread count.' >&2
    exit 2
fi

for count in "${threads[@]}"; do
    [[ $count =~ ^[1-9][0-9]*$ ]] || { echo "Invalid thread count $count" >&2; exit 2; }
done

declare -A binaries
labels=()
for entry in "$@"; do
    label=${entry%%=*}
    binary=${entry#*=}
    if [[ $entry != *=* || ! $label =~ ^[a-zA-Z0-9_-]+$ || ! -x $binary || ${binaries[$label]+set} ]]; then
        echo "Expected a unique LABEL=executable, got $entry" >&2
        exit 2
    fi
    labels+=("$label")
    binaries[$label]=$binary
done

mkdir -- "$output_dir"
export LC_ALL=C
tables=(customer orders lineitem supplier nation region)
for i in "${!tables[@]}"; do
    tables[$i]="$table_dir/${tables[$i]}.tbl"
done

{
    uname -sr
    lscpu | awk '/^(Architecture|CPU\(s\)|Model name):/'
    free -h
    c++ --version | sed -n '1p'
    cmake --version | sed -n '1p'
    sha256sum -- "${tables[@]}"
} > "$output_dir/environment.txt"

expected=$(dirname -- "$0")/../benchmarks/optimized-typed/typed-sf2-1.csv
for ((rep = 1; rep <= repetitions; ++rep)); do
    # Alternate the order across rounds so one thread count does not always run first.
    for ((i = 0; i < ${#threads[@]}; ++i)); do
        index=$i
        if (( rep % 2 == 0 )); then
            index=$((${#threads[@]} - 1 - i))
        fi
        count=${threads[$index]}
        for label in "${labels[@]}"; do
            run="$output_dir/$label-$count-$rep"
            # Read the same inputs before every trial. A run can still evict cached pages.
            cat -- "${tables[@]}" > /dev/null
            echo "Running $label with $count thread(s), repetition $rep"
            /usr/bin/time -f 'wall_s=%e\npeak_rss_kib=%M\nmajor_faults=%F\nfilesystem_inputs=%I' \
                -o "$run.time" "${binaries[$label]}" --r_name ASIA \
                --start_date 1994-01-01 --end_date 1995-01-01 --threads "$count" \
                --table_path "$table_dir" --result_path "$run.csv" > "$run.txt"
            cmp "$expected" "$run.csv"
        done
    done
done
