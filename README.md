# NanoDB

[![CI](https://github.com/Suyash8/nano-db/actions/workflows/ci.yml/badge.svg)](https://github.com/Suyash8/nano-db/actions/workflows/ci.yml)

NanoDB is a small in-memory time-series database written in C++20. It stores `(int64_t timestamp, double value)` pairs in bit-packed blocks using delta-of-delta timestamps and Gorilla-style XOR compression, and comes with a CLI shell, a TCP server, a Python client, and a header-only C++ API.

## Benchmarks

Run on an AMD Ryzen 5 5600H (Linux, GCC 16.2.1, Release `-O3 -DNDEBUG`) with 1,000,000 points per shape (`--seed 42`, block size 1000). Full output is in [benchmarks/RESULTS.md](benchmarks/RESULTS.md).

| Shape | Bytes / Point | Ratio (vs 16 B raw) | Insert Throughput | 100-pt Query p50 | 100-pt Query p99 |
|---|---:|---:|---:|---:|---:|
| `smooth` (sine, amp 10) | 6.74 B | 2.37x | 1.42M ops/sec | 113.24 us | 203.11 us |
| `walk` (random walk) | 6.56 B | 2.44x | 1.42M ops/sec | 110.50 us | 203.52 us |
| `uniform` (random +-1e9) | 8.39 B | 1.91x | 1.15M ops/sec | 142.16 us | 253.57 us |

Uniform random doubles do not compress (~8.25 B per value), so the 1.91x ratio on `uniform` comes from the delta-of-delta timestamp compression (~0.14 B per timestamp).

## Build and Test

Requires CMake 3.15+, a C++20 compiler (`g++` or `clang++`), and Python 3 if you want to run the client script.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
./build/nanodb_benchmark --bench --points 1000000 --shape smooth
```

## Usage

### Shell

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

### TCP Server and Python Client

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

Install the headers and CMake config:

```bash
cmake --install build --prefix /tmp/nanodb-install
```

Then link against `nanodb::nanodb` via `find_package(nanodb REQUIRED)`:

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

Public headers are `nanodb/nanodb.hpp` and `nanodb/simple_time_series.hpp`. Everything else under `include/nanodb/` is internal. A working example is in [examples/library_usage.cpp](examples/library_usage.cpp).

## Design Notes

### Storage and Compression
Points go into fixed-size `TimeSeriesBlock`s (1,000 points by default). Timestamps are delta-of-delta encoded using 7/9/12-bit two's complement buckets (`-64..63`, `-256..255`, `-2048..2047`) plus a 64-bit escape. Values use Gorilla XOR compression with 6-bit leading-zero counts and 6-bit meaningful lengths (`0` represents `64`), so arbitrary doubles (sign flips, subnormals, infinities, adjacent values) round-trip bit-for-bit.

### Snapshots and Concurrency
NanoDB allows concurrent readers (`query`, `save`, `stats`) and serialized writers (`insert`, `load`) via `std::shared_mutex`, tested under ThreadSanitizer with 4 and 16 writer threads. Reads and saves work on a non-mutating `BitWriter::snapshot()` copy owned by `BlockIterator`, so querying or saving never corrupts or closes an active block.

### Ordering and File Format
- Out-of-order timestamps (`ts < last_ts`) are rejected with `std::invalid_argument` so block time ranges stay monotonic for `std::lower_bound`. Duplicate timestamps (`ts == last_ts`) are kept in insertion order.
- Saved files start with the 5-byte magic `NANO2`. Older `NANO` files from v1.0.0 are not compatible and are rejected on load. `load()` parses into a temporary vector first so a bad file does not wipe the current database.

### TCP Protocol
- Commands are newline-terminated (`\n` or `\r\n`), up to 4096 bytes per line. Split packets and pipelined commands in one packet are both buffered and handled per connection.
- `insert`, `save`, and `load` return `OK\n` or `ERR <reason>\n`.
- `query <start> <end>` returns `RESULT <N>\n` followed by `N` lines of `<ts>: <val>\n`.
- `stats` returns `Blocks: <B> Points: <P> CompressedBytes: <C>\n`, and `quit` / `exit` returns `BYE\n` and closes the socket.
- The server uses a fixed worker pool sized to `--max-clients` (default 16); extra connections get `ERR max clients reached\n` and are closed.

## Limitations

- In-memory only (no WAL, compaction, or disk-backed storage engine).
- Stores a single time series per `NanoDB` instance (no metric names or tags).
- Once `std::lower_bound` finds matching blocks, decompression within each block is sequential.
- No auth, TLS, or retention policies on the TCP server.
- No out-of-order write buffer; timestamps must be non-decreasing.

## License

MIT. See [LICENSE](LICENSE).
