# TPC-H Query 5: Performance Comparison

## Dataset
- Scale factor: SF2
- Lineitem records: 11,997,996
- Region: ASIA
- Date range: [1994-01-01, 1995-01-01)

## Implementations

Baseline:
- vector<map<string, string>>
- String-based join keys

Optimized:
- vector of typed structures
- Integer-based join keys
- Thread-local aggregation
- Reserved vector and hash-map capacity

## Results

| Configuration | Baseline | Typed | Speedup |
|---|---:|---:|---:|
| 1 thread | 52.96 s | 13.59 s | 3.90x |
| 4 threads | 35.63 s | 11.60 s | 3.07x |

## Peak Memory

| Configuration | Baseline | Typed |
|---|---:|---:|
| 1 thread | 7042472 KB | 636612 KB |
| 4 threads | 7042908 KB | 636736 KB |

Approximate peak memory reduction: 90.96%.

## Correctness

- Typed 1-thread and 4-thread outputs match.
- Typed output matches baseline 1-thread output.
- Typed output matches baseline 4-thread output.

## Notes

Timings are preliminary individual runs.
End-to-end timings include data loading, query execution and output.
Further repeated measurements are required for final benchmark claims.
