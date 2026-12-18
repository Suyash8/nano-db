# NanoDB

[![CI](https://github.com/Suyash8/nano-db/actions/workflows/ci.yml/badge.svg)](https://github.com/Suyash8/nano-db/actions/workflows/ci.yml)
![C++20](https://img.shields.io/badge/C%2B%2B-20-blue)
![License: MIT](https://img.shields.io/badge/License-MIT-green)

NanoDB is an in-memory C++20 time-series storage engine and header-only library that bit-packs `(int64_t timestamp, double value)` points using delta-of-delta timestamps and Gorilla-style XOR value compression, exposed through a C++ API, CLI shell, framed TCP server, and Python client.

## Measured Performance

Reproducible seeded benchmarks (1,000,000 points/shape, `--seed 42`, Release `-O3 -DNDEBUG`, AMD Ryzen 5 5600H, GCC 16.2.1; full output in [benchmarks/RESULTS.md](benchmarks/RESULTS.md)):

| Shape | Bytes / Point | Compression (vs 16 B raw) | Insert Throughput | 100-pt Query p50 | 100-pt Query p99 |
|---|---:|---:|---:|---:|---:|
| `smooth` (sine, amp 10) | 6.74 B | **2.37x** | 1.42M ops/sec | 113.24 us | 203.11 us |
| `walk` (random walk) | 6.56 B | **2.44x** | 1.42M ops/sec | 110.50 us | 203.52 us |
| `uniform` (random ±1e9) | 8.39 B | **1.91x** | 1.15M ops/sec | 142.16 us | 253.57 us |

> Uniform random doubles are themselves incompressible (~8.25 B/value); the 1.91x overall ratio on `uniform` comes from delta-of-delta timestamp compression (~0.14 B/timestamp).

## Build & Test

**Prerequisites:** CMake 3.15+, a C++20 compiler (`g++` or `clang++`), and Python 3 (optional, for the client script).

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
./build/nanodb_benchmark --bench --points 1000000 --shape smooth
```

## Example Usage

### CLI Shell

```bash
./build/nanodb_shell
```

```text
> insert 1700000000 101.25
OK
> insert 1700000060 101.40
OK
> query 1700000000 1700000100
RESULT 2
1700000000: 101.25
1700000060: 101.4
> stats
Blocks: 1 Points: 2 CompressedBytes: 31
> save sample.nano
OK
> load sample.nano
OK
```

### TCP Server & Python Client

```bash
./build/nanodb_server --port 8080 --max-clients 16
```

```python
from nanodb_client import NanoDBClient

with NanoDBClient(host="127.0.0.1", port=8080) as client:
    client.insert(1700000000, 101.25)
    client.insert(1700000060, 101.40)
    print(client.query(1700000000, 1700000100))
```

### Using It as a Library

Install the headers and CMake package config:

```bash
cmake --install build --prefix /tmp/nanodb-install
```

Link against `nanodb::nanodb` via `find_package(nanodb REQUIRED)`:

```cpp
#include <iostream>
#include "nanodb/nanodb.hpp"

int main() {
    NanoDB db;
    db.insert(1700000000, 101.25);
    db.insert(1700000060, 101.40);
    db.save("/tmp/example.nano");

    NanoDB loaded;
    loaded.load("/tmp/example.nano");
    for (const auto& [ts, val] : loaded.query(1700000000, 1700000100)) {
        std::cout << ts << ": " << val << '\n';
    }
}
```

- **Public API headers:** `nanodb/nanodb.hpp`, `nanodb/simple_time_series.hpp`
- **Internal headers** (subject to change): `bit_writer.hpp`, `bit_reader.hpp`, `timestamp_compressor.hpp`, `timestamp_decompressor.hpp`, `value_compressor.hpp`, `value_decompressor.hpp`, `time_series_block.hpp`, `block_iterator.hpp`, `command_dispatcher.hpp`, `tcp_server.hpp`, `utils.hpp`.
- See [examples/library_usage.cpp](examples/library_usage.cpp) (compiled and run against the installed package in CI).

## How It Works

### Compression & Block Storage
Points are appended into fixed-size `TimeSeriesBlock`s (default 1,000 points). Timestamps use delta-of-delta encoding with two's-complement tiers (`-64..63`, `-256..255`, `-2048..2047`, and a 64-bit escape) in unsigned wrapping arithmetic. Values use Gorilla XOR encoding with a 6-bit leading-zero count and 6-bit meaningful-bit length (`0` encodes `64`), preserving exact IEEE 754 bit patterns across sign flips, subnormals, infinities, and adjacent doubles.

### Non-Mutating Snapshots & Concurrency
**Concurrency guarantee:** NanoDB supports concurrent readers (`query`, `save`, `stats`) alongside serialized writers (`insert`, `load`) protected by a `std::shared_mutex`, verified data-race-free under ThreadSanitizer at 4 and 16 writer threads. Readers and `save()` operate on non-mutating `BitWriter::snapshot()` copies owned by `BlockIterator`, so reads never mutate active blocks and `insert()` continues working cleanly after `query()`, `save()`, or `load()`.

### Timestamp Ordering & File Format
- **Out-of-order & duplicate policy:** Out-of-order inserts (`ts < last_ts`) are rejected with `std::invalid_argument` so block boundaries stay strictly monotonic for `std::lower_bound` range queries. Duplicate timestamps (`ts == last_ts`) are accepted and returned in insertion order.
- **Persistence (`NANO2`):** Binary files use the 5-byte magic header `NANO2` (breaking change from pre-v2.0.0 `NANO` files; legacy files are rejected loudly rather than misread). `load()` validates headers and payload sizes into a staging buffer before replacing in-memory blocks.

### TCP Protocol
- Requests are newline-delimited (`\n`, optional `\r\n`), capped at 4,096 bytes per line; split and pipelined packets are handled in a per-connection buffer.
- `insert`, `save`, and `load` reply `OK\n` on success or `ERR <message>\n` on error.
- `query <start> <end>` replies `RESULT <N>\n` followed by `N` lines of `<timestamp>: <value>\n`.
- `stats` replies `Blocks: <B> Points: <P> CompressedBytes: <C>\n`; `quit` / `exit` replies `BYE\n` and closes the socket.
- Connections are served by a bounded worker thread pool (`--max-clients`, default 16); excess connections receive `ERR max clients reached\n` and are closed.

## What Is Not Done / Limitations

- In-memory only: no write-ahead log (WAL), background compaction, or out-of-core storage.
- Single unnamed time series per `NanoDB` instance (no multi-metric / tag indexing).
- Range queries decompress matched blocks sequentially once `std::lower_bound` selects them.
- No authentication, TLS, or retention policies on the TCP server.
- No out-of-order ingestion buffer or merge-on-read; callers must supply non-decreasing timestamps.

## License

MIT License — see [LICENSE](LICENSE).
