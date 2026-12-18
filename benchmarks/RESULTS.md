# NanoDB Benchmark Results

Measured with `nanodb_benchmark` built in `Release` mode (`-O3 -DNDEBUG`).

## Environment

- **CPU:** AMD Ryzen 5 5600H (x86_64, 12 logical CPUs)
- **OS:** Linux 6.18.66-1-lts
- **Compiler:** g++ (GCC) 16.2.1 20260810
- **Build flags:** `-DCMAKE_BUILD_TYPE=Release` (`-O3 -DNDEBUG`, C++20)
- **Block size:** 1,000 points/block
- **Dataset:** 1,000,000 points per shape, seeded (`--seed 42`), regular 1 s millisecond timestamps, 1,000 random 100-point range queries per shape

## Reproduce

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target nanodb_benchmark --parallel
./build/nanodb_benchmark --bench --points 1000000 --shape all --seed 42
```

## Summary

| Shape | Bytes / Point | Compression Ratio (vs 16 B raw) | Insert Throughput | 100-pt Query p50 | 100-pt Query p99 | Compressed Size |
|---|---:|---:|---:|---:|---:|---:|
| `smooth` (sine around 100, amp 10) | 6.74 B | 2.37x | 1.42M ops/sec | 113.24 us | 203.11 us | 6,743,085 B |
| `walk` (Gaussian random walk) | 6.56 B | 2.44x | 1.42M ops/sec | 110.50 us | 203.52 us | 6,556,455 B |
| `uniform` (uniform random ±1e9) | 8.39 B | 1.91x | 1.15M ops/sec | 142.16 us | 253.57 us | 8,386,357 B |

> **Note on `uniform`:** Random doubles themselves are incompressible (~8.25 B/value), so the 1.91x overall ratio comes from delta-of-delta timestamp compression (~0.14 B/timestamp vs 8 B raw).

## Raw Output

```text
shape: smooth
  bytes_per_point:    6.74 B
  compression_ratio:  2.37x (vs 16 B raw)
  insert_throughput:  1.42M ops/sec (1420291 ops/sec)
  query_100pt_p50:    113.24 us
  query_100pt_p99:    203.11 us
  points:             1000000
  blocks:             1000
  compressed_bytes:   6743085 B
shape: walk
  bytes_per_point:    6.56 B
  compression_ratio:  2.44x (vs 16 B raw)
  insert_throughput:  1.42M ops/sec (1415064 ops/sec)
  query_100pt_p50:    110.50 us
  query_100pt_p99:    203.52 us
  points:             1000000
  blocks:             1000
  compressed_bytes:   6556455 B
shape: uniform
  bytes_per_point:    8.39 B
  compression_ratio:  1.91x (vs 16 B raw)
  insert_throughput:  1.15M ops/sec (1149685 ops/sec)
  query_100pt_p50:    142.16 us
  query_100pt_p99:    253.57 us
  points:             1000000
  blocks:             1000
  compressed_bytes:   8386357 B
```
