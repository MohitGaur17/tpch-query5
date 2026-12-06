# TPC-H Query 5 benchmarks

The first sections cover the map baseline and the earlier typed implementation. The final section covers parallel loading and index construction.

The runs used the same DBGEN 2.14.0 SF2 inputs, `ASIA`, and the date range `[1994-01-01, 1995-01-01)`. The lineitem table contained 11,997,996 rows. Each measured C++ run produced the same [SF2 CSV](optimized-typed/typed-sf2-1.csv), which agrees with the [independent SQLite result](sql-reference.csv) at four decimal places.

## Baseline and final typed implementation

The table reports medians from three sequential trials per configuration. Before timing each trial, the harness read all six input files to give each trial the same cache preparation. The baseline consumed most of the available WSL memory and could evict cached pages during a run. Both binaries used the same jemalloc 5.3.0 allocator with one arena. A default-allocator baseline attempt was stopped after it nearly exhausted WSL RAM and swap. That attempt is excluded from the table.

| Build | Workers | Wall (s) | Load (s) | Query (s) | Peak RSS (KiB) | Trials |
|---|---:|---:|---:|---:|---:|---:|
| `baseline-map` | 1 | 133.30 | 59.037 | 49.710 | 6,207,072 | 3 |
| `baseline-map` | 4 | 131.74 | 63.757 | 23.671 | 6,206,700 | 3 |
| `optimized-typed` | 1 | 13.44 | 12.962 | 0.390 | 416,880 | 3 |
| `optimized-typed` | 4 | 12.27 | 11.926 | 0.269 | 416,900 | 3 |

GNU `time` measures wall time through process exit, including teardown. The program reports loading, query execution, and CSV writing separately. Peak RSS is the median of each trial’s maximum. All trial timings and I/O counters are in [trials.csv](trials.csv).

The baseline-to-typed median wall-time ratios were 9.92× at one worker and 10.74× at four. Peak RSS fell 93.3% in both configurations. Four workers reduced the typed median query time from 0.390 s to 0.269 s. Serial loading accounted for most of the end-to-end time.

Baseline wall time ranged from 84.03 to 140.48 s at one worker and from 77.65 to 222.86 s at four. The slowest baseline trial recorded 145,569 major page faults. The median wall-time ratios describe the whole program on this machine under the observed memory and I/O conditions.

## Isolated loader changes

The three stages below used one worker, the same compiler and allocator settings, and three trials each. Each row adds one change to the row above it.

| Build stage | Wall (s) | Load (s) | Query (s) | Peak RSS (KiB) | Trials |
|---|---:|---:|---:|---:|---:|
| Correctness fixes | 11.15 | 10.828 | 0.312 | 637,396 | 3 |
| + Lineitem reserve | 10.35 | 10.002 | 0.307 | 417,112 | 3 |
| + In-place field parsing | 8.59 | 8.274 | 0.279 | 417,216 | 3 |

The reserve adjustment uses 127 bytes per expected lineitem row. The SF2 data averages about 128 bytes per row, so the new estimate reserves about 12.07 million objects for 12.00 million records. The previous estimate reserved about 10.95 million and the vector grew during loading. The parser change reuses the input line as the backing buffer for fields and retains the same `strtol` and `strtod` conversions. The median loading time fell 17% from the reserve-only stage.

## Original measurements

The original wall times were 52.96 s and 35.63 s for the map baseline, and 13.59 s and 11.60 s for the first typed implementation, with one and four workers respectively. These are preliminary individual runs. The original typed logs show different filesystem input counts between the two thread configurations. [Baseline notes](baseline/results.txt), [typed 1-thread log](optimized-typed/time-1.txt), [typed 4-thread log](optimized-typed/time-4.txt)

## Reproduce the measurements

The commands use CMake 3.10 or later, Bash, GNU `time`, Python 3 for validation, and the Release build flags `-O3 -DNDEBUG -std=c++11`. The measured machine was WSL2 on an Intel Core i9-13900H with 20 logical CPUs and 7.6 GiB of visible RAM. It used GCC 15.2.0 and CMake 4.2.3. [Dataset hashes and environment](environment.txt)

From the repository root, prepare the earlier typed version, baseline, and two intermediate sources. The patches describe the two measured changes and can be reversed in a scratch directory.

```bash
project=$PWD
data=$(realpath ../tpch-data/sf2)
scratch=$(mktemp -d)
mkdir -p "$scratch"/{baseline,checked,reserve,previous}
git archive baseline-map-v1 | tar -xf - -C "$scratch/baseline"
git archive ebdedd3 | tar -xf - -C "$scratch/previous"

for stage in checked reserve; do
    cp -R "$scratch/previous/"{CMakeLists.txt,src,include} "$scratch/$stage/"
    (cd "$scratch/$stage" && git apply -R "$project/benchmarks/stages/in-place.patch")
done
(cd "$scratch/checked" && git apply -R "$project/benchmarks/stages/reserve.patch")

for stage in baseline checked reserve; do
    mkdir -p "$scratch/$stage/build"
    (cd "$scratch/$stage/build" && cmake \
        -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_EXTENSIONS=OFF ..)
    cmake --build "$scratch/$stage/build"
done
mkdir -p "$scratch/final"
(cd "$scratch/final" && cmake \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_EXTENSIONS=OFF "$scratch/previous")
cmake --build "$scratch/final"
```

Set `LD_PRELOAD` to the installed jemalloc 5 shared library for the allocator configuration used below. Run from the project checkout.

```bash
export LD_PRELOAD=/usr/lib/x86_64-linux-gnu/libjemalloc.so.2
export MALLOC_CONF=narenas:1

scripts/benchmark.sh "$data" "$scratch/typed-stages" 3 1 \
    checked="$scratch/checked/build/tpch_query5" \
    reserve="$scratch/reserve/build/tpch_query5" \
    in-place="$scratch/final/tpch_query5"
scripts/benchmark.sh "$data" "$scratch/final-runs" 3 1,4 \
    optimized-typed="$scratch/final/tpch_query5" \
    baseline-map="$scratch/baseline/build/tpch_query5"

unset LD_PRELOAD MALLOC_CONF
```

Each invocation writes a fresh output directory with a CSV, internal timings, and GNU `time` metrics per trial. The harness compares each CSV with the committed SF2 result and stops on a mismatch. The raw measurements include page faults and filesystem inputs to help identify trials affected by memory and cache pressure.

## Parallel loading and query execution

This follow-up compares the parallel implementation with the previous typed build at `8daa70e`. Both used GCC 15.2 and matching C++11 Release flags on the same WSL2 machine with the default allocator. The harness pre-read all six SF2 tables before each timed run and ran each configuration three times sequentially. Every output matched the independent SQL reference byte for byte. [Raw trials](parallel-trials.csv)

| Build | Workers | Median wall (s) | Median load (s) | Median query (s) | Median peak RSS (KiB) |
|---|---:|---:|---:|---:|---:|
| Previous typed | 1 | 8.53 | 8.182 | 0.307 | 418,504 |
| Previous typed | 4 | 8.47 | 8.225 | 0.213 | 418,468 |
| Parallel before hash tuning | 1 | 8.69 | 8.184 | 0.472 | 321,084 |
| Parallel before hash tuning | 4 | 2.72 | 2.530 | 0.150 | 320,808 |
| Parallel with hash tuning | 1 | 8.58 | 8.194 | 0.324 | 323,008 |
| Parallel with hash tuning | 4 | 2.68 | 2.539 | 0.112 | 322,492 |

With the tuned implementation, four workers reduced median wall time from 8.58 s to 2.68 s (3.20×). Median loading time went from 8.194 s to 2.539 s, and query time went from 0.324 s to 0.112 s. The four-worker build used about 315 MiB peak RSS, compared with about 409 MiB for the previous typed build.

The 3.20× result falls short of the separate 4.00× end-to-end target. The assignment requires reporting both runtimes. The terminal capture records a separate demonstration of the current parallel build at both thread counts. [Assignment brief](https://github.com/zettagrv/tpch-query5) · [Parallel terminal capture](evidence/parallel-terminal.png) · [Transcript](evidence/parallel-terminal.txt)

The hash tuning lowered the eligible-order index load factor to 0.25. It improved median query time at both worker counts compared with the initial parallel implementation. The tuning trials ran in a separate batch with the same setup. In the raw CSV, `parallel` refers to the initial parallel build and `candidate` to the adopted tuned build.

To reproduce from the parallel checkout:

```bash
project=$PWD
data=$(realpath ../tpch-data/sf2)
scratch=$(mktemp -d)
mkdir -p "$scratch"/{previous,previous-build,parallel-build}
git archive 8daa70e | tar -xf - -C "$scratch/previous"
(cd "$scratch/previous-build" && cmake -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_CXX_EXTENSIONS=OFF '-DCMAKE_CXX_FLAGS=-Wall -Wextra -Wpedantic' ../previous)
(cd "$scratch/parallel-build" && cmake -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_CXX_EXTENSIONS=OFF '-DCMAKE_CXX_FLAGS=-Wall -Wextra -Wpedantic' "$project")
cmake --build "$scratch/previous-build"
cmake --build "$scratch/parallel-build"
scripts/benchmark.sh "$data" "$scratch/trials" 3 1,4 \
    previous="$scratch/previous-build/tpch_query5" \
    parallel="$scratch/parallel-build/tpch_query5"
```
