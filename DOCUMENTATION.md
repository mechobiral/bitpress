# Bitpress Documentation

Reference for [`include/bitpress/bitpress.hpp`](include/bitpress/bitpress.hpp) and [`CMakeLists.txt`](CMakeLists.txt) (`v0.1.0`).

## Contents

1. [Overview](#overview)
2. [Setup](#setup)
3. [API](#api)
4. [Wire Format](#wire-format)
5. [Walkthrough Example](#walkthrough-example)
6. [Buffer Sizing](#buffer-sizing)
7. [Edge Cases & Safety](#edge-cases--safety)
8. [Portability](#portability)
9. [Running the Examples](#running-the-examples)

---

## Overview

Bitpress is a small header-only C++17 codec for lossless compression of `int16_t` arrays:

1. **Anchor + delta coding:** Stores `input[0]` directly, then computes each next value as `int32_t delta = input[i] - input[i - 1]`. Using `int32_t` avoids overflow across the full `int16_t` range (`-32768` to `32767`).
2. **ZigZag encoding:** Turns signed deltas into unsigned numbers so small negative and positive deltas stay small (`0 -> 0`, `-1 -> 1`, `1 -> 2`, `-2 -> 3`, `2 -> 4`, ...).
3. **Chunked bit-packing:** Splits deltas into chunks of `BITPRESS_CHUNK_SIZE` (default `8`). Each chunk starts with a 1-byte `max_bit_width`, followed by every delta in that chunk packed MSB-first at that exact bit width.

It only includes `<cstddef>` and `<cstdint>`, does no heap allocation, and uses a small stack array (`uint32_t temp_chunk[BITPRESS_CHUNK_SIZE]`) while encoding.

---

## Setup

### CMake

[`CMakeLists.txt`](CMakeLists.txt) requires CMake 3.16+ and C++17, and defines:

- `bitpress`: an `INTERFACE` library exposing `include/`
- `BITPRESS_BUILD_EXAMPLES` (default `ON`): builds `bitpress_demo` and the three programs in `examples/`

```cmake
set(BITPRESS_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
add_subdirectory(path/to/bitpress)
target_link_libraries(my_app PRIVATE bitpress)
```

`CMakeLists.txt` does not define `install()` rules yet, so use `add_subdirectory` or copy the header directly.

### Single Header

Copy [`include/bitpress/bitpress.hpp`](include/bitpress/bitpress.hpp) into your include path and compile with C++17:

```bash
c++ -std=c++17 -O2 -Iinclude src/main.cpp -o bitpress_demo
```

---

## API

Everything except the chunk-size macro is inside `namespace Bitpress`.

### `BITPRESS_CHUNK_SIZE`

```cpp
#ifndef BITPRESS_CHUNK_SIZE
#define BITPRESS_CHUNK_SIZE 8
#endif
```

Maximum number of deltas per chunk. You can override it before including the header or with `-DBITPRESS_CHUNK_SIZE=<N>`.

Note that the chunk size is **not** written into the encoded stream header, so encoder and decoder must be compiled with the same `BITPRESS_CHUNK_SIZE`.

### Helpers

#### `Bitpress::zigzag_encode`

```cpp
inline uint32_t zigzag_encode(int32_t n);
```

Implemented as `(n << 1) ^ (n >> 31)`. Maps signed integers to unsigned integers:

| `n` | `zigzag_encode(n)` | Bits |
| ---: | ---: | ---: |
| `0` | `0` | `0` |
| `-1` | `1` | `1` |
| `1` | `2` | `2` |
| `-2` | `3` | `2` |
| `2` | `4` | `3` |
| `-65535` | `131069` (`0x1FFFD`) | `17` |
| `65535` | `131070` (`0x1FFFE`) | `17` |

#### `Bitpress::zigzag_decode`

```cpp
inline int32_t zigzag_decode(uint32_t n);
```

Implemented as `(n >> 1) ^ (-(n & 1))`. Reverses `zigzag_encode`.

#### `Bitpress::bit_width`

```cpp
inline uint8_t bit_width(uint32_t n);
```

Returns `0` for `0`, otherwise the minimum number of bits needed to store `n` (`1..32`). Uses `32 - __builtin_clz(n)` on GCC/Clang and a simple right-shift loop on other compilers.

### Codec Functions

#### `Bitpress::encode`

```cpp
inline size_t encode(const int16_t* input, size_t input_size, uint8_t* output);
```

- `input`: Source array of `int16_t` samples.
- `input_size`: Number of samples (stored in a 4-byte field, so must fit in `uint32_t`).
- `output`: Destination buffer owned by the caller (must be large enough—see [Buffer Sizing](#buffer-sizing)).
- **Returns:** Number of bytes written to `output`, or `0` if `input_size == 0` (nothing is written).

#### `Bitpress::decode`

```cpp
inline size_t decode(const uint8_t* input, size_t input_size, int16_t* output);
```

- `input`: Encoded byte buffer.
- `input_size`: Number of bytes available in `input`.
- `output`: Destination `int16_t` array owned by the caller (must fit the sample count stored in bytes `0..3`).
- **Returns:** Number of decoded samples, or `0` if `input_size < 6`, the stored count is `0`, a chunk header is missing, or chunk data is truncated.

---

## Wire Format

There are no magic bytes or checksums. All multi-byte fields are big-endian.

```text
Bytes 0..3 : sample count (uint32_t, big-endian)
Bytes 4..5 : anchor = input[0] (2 bytes, big-endian)
Bytes 6..  : chunks of up to BITPRESS_CHUNK_SIZE deltas
```

- If `sample_count == 1`, there are no chunks and the output is just `6` bytes.
- Otherwise, there are `ceil((sample_count - 1) / BITPRESS_CHUNK_SIZE)` chunks. The last chunk may have fewer than `BITPRESS_CHUNK_SIZE` deltas.
- Deltas continue across chunk boundaries: the first delta of each chunk is relative to the last sample of the previous chunk (or `anchor` for chunk 0).

Each chunk looks like:

```text
Byte 0     : max_bit_width (w, uint8_t)
Bytes 1..P : k deltas packed MSB-first at w bits each, P = ceil(k * w / 8)
```

- If `w == 0`, no payload bytes are written—only the `0x00` width byte.
- If `k * w` is not a multiple of 8, the leftover low bits in the last byte are zero-padded. The decoder resets its bit buffer at the start of every chunk, so padding is ignored automatically.

---

## Walkthrough Example

Input from [`src/main.cpp`](src/main.cpp): `{100, 86, 0, 101}` (`4` samples, `8` raw bytes).

1. **Header (`6` bytes):**
   - Count `4`: `00 00 00 04`
   - Anchor `100`: `00 64`
2. **Chunk 0 (`3` deltas):**

   | Step | Change | Delta | ZigZag | Bits | Binary | Hex |
   | ---: | :--- | ---: | ---: | ---: | :--- | :--- |
   | `0` | `100 -> 86` | `-14` | `27` | `5` | `00011011` | `1B` |
   | `1` | `86 -> 0` | `-86` | `171` | `8` | `10101011` | `AB` |
   | `2` | `0 -> 101` | `101` | `202` | `8` | `11001010` | `CA` |

   - `max_bit_width = 8` (`08`)
   - Payload: `1B AB CA`
3. **Output (`10` bytes):**

```text
00 00 00 04  00 64  08  1B AB CA
   count     anchor  w   payload
```

For only 4 samples with big jumps, the 6-byte header + 1-byte chunk width make the output 2 bytes bigger than raw. With longer, smoother streams (like `basic_roundtrip` and `sensor_telemetry`), it shrinks noticeably.

---

## Buffer Sizing

The largest possible difference between two `int16_t` values is `32767 - (-32768) = 65535`. ZigZag maps `65535` to `131070` (`0x1FFFE`), which takes **`17` bits**.

With `C = BITPRESS_CHUNK_SIZE` (default `8`), `D = N - 1` deltas, `F = D / C` full chunks, and `R = D % C` remaining deltas (`N > 0`):

- **Exact worst case:**
  - Full chunk max bytes: `1 + (C * 17 + 7) / 8` (`18` bytes when `C = 8`)
  - Partial chunk max bytes (if `R > 0`): `1 + (R * 17 + 7) / 8`
  - Total: `6 + F * full_chunk_max + rem_chunk_max`
- **Simple safe upper bound (for `C = 8`):**
  - `6 + ((N - 1 + 7) / 8) * 18` bytes
- **Best case (all values equal, `w == 0`):**
  - `6 + ((N - 1 + C - 1) / C)` bytes

### Size of a Full 8-Sample Chunk (Raw = `16` bytes)

| `max_bit_width` | Delta Range | Chunk Size | Difference |
| ---: | :--- | ---: | :--- |
| `0` | `0` | `1` B | `-15` B (`93.8%` saved) |
| `1` | `-1..0` | `2` B | `-14` B (`87.5%` saved) |
| `2` | `-2..1` | `3` B | `-13` B (`81.3%` saved) |
| `3` | `-4..3` | `4` B | `-12` B (`75.0%` saved) |
| `4` | `-8..7` | `5` B | `-11` B (`68.8%` saved) |
| `8` | `-128..127` | `9` B | `-7` B (`43.8%` saved) |
| `12` | `-2048..2047` | `13` B | `-3` B (`18.8%` saved) |
| `14` | `-8192..8191` | `15` B | `-1` B (`6.3%` saved) |
| `15` | `-16384..16383` | `16` B | `0` B (break-even) |
| `16` | `-32768..32767` | `17` B | `+1` B (larger) |
| `17` | `-65535..65535` | `18` B | `+2` B (larger) |

---

## Edge Cases & Safety

- **No null checks or output capacity checks:** Callers must pass valid pointers and buffers large enough for `encode` and `decode`.
- **Partial writes on error:** If `decode` hits truncation partway through and returns `0`, earlier slots in `output` may already be written. Ignore `output` when `decode` returns `0`.
- **Untrusted input:** `decode` does not reject `max_bit_width > 32`, where `1U << max_bit_width` is undefined behavior. Before decoding untrusted bytes, check the header count, confirm every chunk has `width <= 17`, and verify the byte length matches. [`examples/edge_cases_and_safety.cpp`](examples/edge_cases_and_safety.cpp) shows a small helper that does this.
- **Trailing bytes:** `decode` stops once `sample_count` samples are read and ignores any extra bytes after that.
- **Count truncation:** `encode` only stores the lower 32 bits of `input_size`.

---

## Portability

- **`bit_width`:** Uses `__builtin_clz` on GCC and Clang, with a plain shift-loop fallback on other compilers (e.g. MSVC).
- **Signed shift in `zigzag_encode`:** Relies on arithmetic right shift for `n >> 31`, which is standard on GCC, Clang, and MSVC. Note also that `n << 1` on a negative `int32_t` is technically UB in C++17 (though GCC/Clang/MSVC handle it as two's-complement shift).
- **Endianness:** Reads and writes bytes with explicit shifts, so the encoded format doesn't depend on host endianness.
- **Header comment:** Line 53 has a minor typo in the closing `#endif` comment (`__GNUCC__`); it does not affect compilation.

---

## Running the Examples

```bash
cmake -S . -B build
cmake --build build

./build/bitpress_demo
./build/basic_roundtrip
./build/sensor_telemetry
./build/edge_cases_and_safety
```

Each example checks round-trip equality explicitly (not with `assert()`) and exits `0` on success or `1` on failure.

- [`src/main.cpp`](src/main.cpp): 4-sample walkthrough (`8 B -> 10 B`).
- [`examples/basic_roundtrip.cpp`](examples/basic_roundtrip.cpp): 16-sample gradual wave (`32 B -> 13 B`, `2.46x`).
- [`examples/sensor_telemetry.cpp`](examples/sensor_telemetry.cpp): 65-sample sensor burst with plateau, drift, spike, and recovery (`130 B -> 37 B`, `3.51x`).
- [`examples/edge_cases_and_safety.cpp`](examples/edge_cases_and_safety.cpp): Empty input, single sample, 0-bit constant chunks (`34 B -> 8 B`), 17-bit expansion (`18 B -> 24 B`), frame validation, and truncation checks.
