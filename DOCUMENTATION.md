# Bitpress Documentation

Reference for [`bitpress.hpp`](bitpress.hpp) — a single-header C++17 codec for lossless compression of `int16_t` arrays.

1. [Overview](#overview)
2. [Setup](#setup)
3. [API](#api)
4. [Wire Format](#wire-format)
5. [Walkthrough Example](#walkthrough-example)
6. [Buffer Sizing](#buffer-sizing)
7. [Edge Cases & Safety](#edge-cases--safety)
8. [Portability](#portability)

## Overview

Bitpress compresses `int16_t` streams in three steps:

1. **Delta coding:** Stores `input[0]` directly as an anchor, then each subsequent delta as `int32_t(input[i]) - input[i - 1]` to avoid overflow across `-32768..32767`.
2. **ZigZag encoding:** Maps signed deltas to unsigned integers (`0 -> 0`, `-1 -> 1`, `1 -> 2`, `-2 -> 3`, `2 -> 4`, ...) so small negative deltas don't need leading sign bits.
3. **Chunked bit-packing:** Groups deltas into chunks of `BITPRESS_CHUNK_SIZE` (default `8`), writes the chunk's `max_bit_width` in `1` byte, and packs each delta MSB-first using exactly that many bits.

Dependencies are `<cstddef>` and `<cstdint>` only, with no heap allocation (uses `uint32_t temp_chunk[BITPRESS_CHUNK_SIZE]` on the stack during `encode`).

## Setup

Drop [`bitpress.hpp`](bitpress.hpp) into your project (or include path) and compile with C++17:

```bash
c++ -std=c++17 -O2 main.cpp -o app
```

## API

All functions live in `namespace Bitpress`.

### `BITPRESS_CHUNK_SIZE`

```cpp
#ifndef BITPRESS_CHUNK_SIZE
#define BITPRESS_CHUNK_SIZE 8
#endif
```

Maximum number of deltas per chunk (must be `>= 1`). Override before including `bitpress.hpp` or via `-DBITPRESS_CHUNK_SIZE=<N>`. Because this value is **not** stored in the frame header, encoder and decoder must be compiled with the same value.

### Codec Functions

```cpp
inline size_t encode(const int16_t* input, size_t input_size, uint8_t* output);
inline size_t decode(const uint8_t* input, size_t input_size, int16_t* output);
```

- **`encode`**
  - Writes the compressed frame into caller-owned `output` (see [Buffer Sizing](#buffer-sizing)).
  - `input_size` must fit in `uint32_t`.
  - Returns bytes written, or `0` if `input_size == 0` (nothing written).
- **`decode`**
  - Reads up to `input_size` bytes from `input` into caller-owned `output` (must fit the declared sample count in bytes `0..3`).
  - Returns decoded sample count, or `0` if `input_size < 6`, the stored count is `0`, or chunk data is truncated.

### Helpers

| Signature | Behavior |
| :--- | :--- |
| `inline uint32_t zigzag_encode(int32_t n)` | `(n << 1) ^ (n >> 31)` — signed to unsigned |
| `inline int32_t zigzag_decode(uint32_t n)` | `(n >> 1) ^ (-(n & 1))` — unsigned to signed |
| `inline uint8_t bit_width(uint32_t n)` | `0` for `0`, otherwise minimum bits (`1..32`) |

| `n` | `zigzag_encode(n)` | Bits |
| ---: | ---: | ---: |
| `0` | `0` | `0` |
| `-1` | `1` | `1` |
| `1` | `2` | `2` |
| `-2` | `3` | `2` |
| `2` | `4` | `3` |
| `-65535` | `131069` (`0x1FFFD`) | `17` |
| `65535` | `131070` (`0x1FFFE`) | `17` |

## Wire Format

No magic bytes or checksums. All multi-byte fields are big-endian; packed deltas are MSB-first.

```text
Bytes 0..3 : sample count (uint32_t, big-endian)
Bytes 4..5 : anchor = input[0] (2 bytes, big-endian)
Bytes 6..  : ceil((sample_count - 1) / BITPRESS_CHUNK_SIZE) chunks
```

Each chunk contains `k` deltas (`1 <= k <= BITPRESS_CHUNK_SIZE`):

```text
Byte 0     : max_bit_width (w, uint8_t)
Bytes 1..P : k deltas packed MSB-first at w bits each, P = ceil(k * w / 8)
```

- If `sample_count == 1`, there are no chunks (`6` bytes total).
- Deltas cross chunk boundaries: a chunk's first delta is relative to the previous chunk's last sample (or `anchor` for chunk 0).
- If `w == 0`, only the `0x00` width byte is written.
- Unused low bits in the last byte of a chunk are zero-padded and ignored on decode.

## Walkthrough Example

Input: `{100, 86, 0, 101}` (`4` samples, `8` raw bytes).

- **Header (`6` bytes):** count `4` (`00 00 00 04`), anchor `100` (`00 64`).
- **Chunk 0 (`3` deltas, `max_bit_width = 8`):**

  | Step | Transition | Delta | ZigZag | Bits | Hex |
  | ---: | :--- | ---: | ---: | ---: | :--- |
  | `0` | `100 -> 86` | `-14` | `27` | `5` | `1B` |
  | `1` | `86 -> 0` | `-86` | `171` | `8` | `AB` |
  | `2` | `0 -> 101` | `101` | `202` | `8` | `CA` |

- **Output (`10` bytes):** `00 00 00 04  00 64  08  1B AB CA`

Very short streams with large jumps expand because of the 6-byte header and 1-byte chunk width; longer, smoother streams compress significantly.

## Buffer Sizing

The maximum `int16_t` delta is `±65535`, which ZigZag encodes to at most `131070` (`17` bits).

For `N == 0`, `encode` writes `0` bytes. For `N > 0`, let `C = BITPRESS_CHUNK_SIZE`, `D = N - 1`, `F = D / C`, and `R = D % C`:

- **Exact worst case:** `6 + F * (1 + (C * 17 + 7) / 8) + (R ? 1 + (R * 17 + 7) / 8 : 0)`
- **Simple upper bound (`C = 8`):** `6 + ((N - 1 + 7) / 8) * 18`
- **Best case (`w == 0`):** `6 + (N - 1 + C - 1) / C`

### Full 8-Sample Chunk Size (Raw = `16` bytes)

| `w` (bits) | Delta Range | Chunk Size | vs Raw |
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
| `17` | `-65535..65535`\* | `18` B | `+2` B (larger) |

\* Reachable range for `int16_t` deltas (17-bit ZigZag itself spans `-65536..65535`).

## Edge Cases & Safety

- **No null or capacity checks:** Callers must pass valid pointers and sufficiently sized output buffers.
- **Partial writes on error:** If `decode` fails mid-stream and returns `0`, earlier elements of `output` may already be overwritten; discard `output` on failure.
- **Trailing bytes:** `decode` stops after reading `sample_count` samples and ignores any remaining bytes.
- **Count truncation:** `encode` writes only the low 32 bits of `input_size`. Passing more than `UINT32_MAX` samples silently corrupts the frame header.
- **Untrusted input:** `decode` does not validate `max_bit_width`; values `> 32` trigger undefined behavior (`1U << max_bit_width`). Validate framing, bit widths (`<= 17`), and exact length before calling `decode`:

```cpp
bool peek_sample_count(const uint8_t* data, std::size_t size, uint32_t& out_count) {
  if (data == nullptr || size < 6) return false;
  out_count = (static_cast<uint32_t>(data[0]) << 24) |
              (static_cast<uint32_t>(data[1]) << 16) |
              (static_cast<uint32_t>(data[2]) << 8) |
              static_cast<uint32_t>(data[3]);
  return out_count > 0;
}

bool validate_frame(const uint8_t* data, std::size_t size, std::size_t max_samples) {
  uint32_t count = 0;
  if (!peek_sample_count(data, size, count) || count > max_samples) return false;

  std::size_t pos = 6;
  std::size_t remaining = count - 1;
  while (remaining > 0) {
    if (pos >= size) return false;
    const uint8_t width = data[pos++];
    if (width > 17) return false;
    const std::size_t chunk_samples =
        (remaining < BITPRESS_CHUNK_SIZE) ? remaining : BITPRESS_CHUNK_SIZE;
    const std::size_t payload_bytes =
        (chunk_samples * static_cast<std::size_t>(width) + 7) / 8;
    if (payload_bytes > size - pos) return false;
    pos += payload_bytes;
    remaining -= chunk_samples;
  }
  return pos == size;
}
```

## Portability

- **`bit_width`:** Uses `__builtin_clz` on GCC/Clang and a right-shift loop elsewhere (e.g., MSVC).
- **Endianness:** Explicit byte shifts keep the wire format independent of host endianness.
- **Two's-complement shift assumptions:** `zigzag_encode` uses `(n << 1) ^ (n >> 31)` and `decode` uses `input[in_idx++] << 24`. Technically UB in C++17 when shifting into/out of a signed `int`/`int32_t` sign bit (e.g., negative `n`, or `sample_count >= 0x80000000`), though handled identically as two's-complement shifts on GCC, Clang, and MSVC.
