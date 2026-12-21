# Bitpress

Header-only C++17 library for lossless compression of `int16_t` arrays using delta encoding, ZigZag encoding, and chunked bit-packing.

- **Single header:** [`include/bitpress/bitpress.hpp`](include/bitpress/bitpress.hpp) (uses only `<cstddef>` and `<cstdint>`)
- **No heap allocation:** Uses only small stack variables and caller-owned buffers
- **Simple format:** Big-endian header, MSB-first bit-packed chunks (default `8` deltas per chunk)
- **License:** MIT

See [`DOCUMENTATION.md`](DOCUMENTATION.md) for the API reference, byte layout, buffer sizing, and usage notes.

## How It Works

Sensor data and other `int16_t` streams usually change slowly from one sample to the next, so raw 16-bit values waste a lot of bits. Bitpress compresses them in three steps:

1. **Delta coding:** Store the first value as-is (anchor), then store each next value as `current - previous`.
2. **ZigZag encoding:** Map signed deltas (`0, -1, 1, -2, 2, ...`) to small unsigned values (`0, 1, 2, 3, 4, ...`).
3. **Chunked bit-packing:** Group deltas into chunks of `BITPRESS_CHUNK_SIZE` (default `8`), save the chunk's max bit width in `1` byte, and pack each delta in that chunk using only that many bits. A sudden spike only widens its own chunk.

## Quick Start

### Minimal Example

```cpp
#include "bitpress/bitpress.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

int main() {
  const std::array<int16_t, 4> input = {100, 86, 0, 101};
  std::array<uint8_t, 14> encoded{};  // Safe max size for 4 samples
  std::array<int16_t, 4> decoded{};

  const std::size_t encoded_bytes =
      Bitpress::encode(input.data(), input.size(), encoded.data());
  const std::size_t decoded_count =
      Bitpress::decode(encoded.data(), encoded_bytes, decoded.data());

  return (decoded_count == input.size() && decoded == input) ? 0 : 1;
}
```

### Build and Run with CMake

Requires CMake 3.16+ and a C++17 compiler.

```bash
cmake -S . -B build
cmake --build build

./build/bitpress_demo
./build/basic_roundtrip
./build/sensor_telemetry
./build/edge_cases_and_safety
```

To use Bitpress in another CMake project without building the examples:

```cmake
set(BITPRESS_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
add_subdirectory(path/to/bitpress)
target_link_libraries(your_target PRIVATE bitpress)
```

Or just copy [`include/bitpress/bitpress.hpp`](include/bitpress/bitpress.hpp) into your project and compile with C++17.

To override the chunk size (default `8`), define `BITPRESS_CHUNK_SIZE` before including the header or pass `-DBITPRESS_CHUNK_SIZE=16`. Encoder and decoder must use the same chunk size.

## Wire Format

Multi-byte values are big-endian. Packed deltas inside each chunk are MSB-first.

| Field | Size | Notes |
| :--- | :--- | :--- |
| Sample count | `4` bytes | Number of `int16_t` samples (`uint32_t`, big-endian) |
| Anchor | `2` bytes | First sample `input[0]` (big-endian) |
| Chunk | `1 + ceil(k * w / 8)` bytes | `1`-byte max bit width `w`, then `k` deltas packed at `w` bits each (last byte zero-padded) |

If all deltas in a chunk are `0` (`w == 0`), the chunk is just that single `0x00` byte.

## Examples

| Target | Source | Description | Result |
| :--- | :--- | :--- | :--- |
| `bitpress_demo` | [`src/main.cpp`](src/main.cpp) | Encodes `{100, 86, 0, 101}`, prints hex output, checks round-trip | `8 B -> 10 B` (`00 00 00 04 00 64 08 1B AB CA`), `PASS` |
| `basic_roundtrip` | [`examples/basic_roundtrip.cpp`](examples/basic_roundtrip.cpp) | Computes worst-case buffer size at compile time, prints ratio, checks round-trip | `32 B -> 13 B` (`2.46x`, `59.38%` smaller), `PASS` |
| `sensor_telemetry` | [`examples/sensor_telemetry.cpp`](examples/sensor_telemetry.cpp) | 65-sample stream with flat, drifting, spiking, and calm sections; prints each chunk's bit width | `130 B -> 37 B` (`3.51x`, `71.54%` smaller), `PASS` |
| `edge_cases_and_safety` | [`examples/edge_cases_and_safety.cpp`](examples/edge_cases_and_safety.cpp) | Tests empty input, single sample, constant values, 17-bit expansion, frame validation, and truncation | `6/6` checks `PASS` |

### Output from `sensor_telemetry`

```text
Header: 6 bytes (4-byte count + 2-byte anchor)
Chunk | Samples | Max Width (bits) | Encoded Bytes | Raw Bytes
------+---------+------------------+---------------+----------
    0 |       8 |                0 |             1 |        16
    1 |       8 |                0 |             1 |        16
    2 |       8 |                3 |             4 |        16
    3 |       8 |                3 |             4 |        16
    4 |       8 |                3 |             4 |        16
    5 |       8 |               10 |            11 |        16
    6 |       8 |                2 |             3 |        16
    7 |       8 |                2 |             3 |        16

Total raw     : 130 bytes
Total encoded : 37 bytes
Ratio         : 3.51x (71.54% smaller)
Round-trip    : PASS
```

## Good to Know

- **Can expand noisy data:** The biggest possible `int16_t` delta is `±65535`, which ZigZag encodes to `17` bits. A full chunk of 8 samples breaks even at `15` bits (`16` bytes) and expands at `16`–`17` bits (`17`–`18` bytes).
- **Caller checks buffer size:** `encode` and `decode` don't take an output size or check for `nullptr`. For untrusted bytes, validate the header count, chunk bit widths (`<= 17`), and length first (see [`examples/edge_cases_and_safety.cpp`](examples/edge_cases_and_safety.cpp)).
- **Matching chunk size:** If you change `BITPRESS_CHUNK_SIZE`, both sides must compile with the same value because it isn't stored in the header.
- **Sample limit:** Count is stored in 4 bytes (`uint32_t`).
- **Type:** Only supports `int16_t` arrays.

## Project Layout

```text
bitpress/
├── CMakeLists.txt
├── DOCUMENTATION.md
├── README.md
├── examples/
│   ├── basic_roundtrip.cpp
│   ├── edge_cases_and_safety.cpp
│   └── sensor_telemetry.cpp
├── include/
│   └── bitpress/
│       └── bitpress.hpp
└── src/
    └── main.cpp
```
