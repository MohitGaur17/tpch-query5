# TPC-H Query 5 benchmarks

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

From the final `master` checkout, prepare the baseline and the two intermediate sources. The patches describe the two measured changes and can be reversed in a scratch directory.

```bash
project=$PWD
data=$(realpath ../tpch-data/sf2)
scratch=$(mktemp -d)
mkdir -p "$scratch"/{baseline,checked,reserve}/{src,include}
git archive baseline-map-v1 | tar -xf - -C "$scratch/baseline"

for stage in checked reserve; do
    cp CMakeLists.txt "$scratch/$stage/"
    cp src/*.cpp "$scratch/$stage/src/"
    cp include/*.hpp "$scratch/$stage/include/"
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
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_EXTENSIONS=OFF "$project")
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
