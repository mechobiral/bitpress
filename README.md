# Bitpress

Header-only C++17 library for lossless compression of `int16_t` arrays using delta encoding, ZigZag encoding, and chunked bit-packing.

- **Single header:** [`bitpress.hpp`](bitpress.hpp) (uses only `<cstddef>` and `<cstdint>`)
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
#include "bitpress.hpp"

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

### Usage

Drop [`bitpress.hpp`](bitpress.hpp) into your project, `#include "bitpress.hpp"`, and compile with C++17:

```bash
c++ -std=c++17 -O2 main.cpp -o app
```

To override the chunk size (default `8`), define `BITPRESS_CHUNK_SIZE` before including the header or pass `-DBITPRESS_CHUNK_SIZE=16`. Encoder and decoder must use the same chunk size.

## Wire Format

Multi-byte values are big-endian. Packed deltas inside each chunk are MSB-first.

| Field | Size | Notes |
| :--- | :--- | :--- |
| Sample count | `4` bytes | Number of `int16_t` samples (`uint32_t`, big-endian) |
| Anchor | `2` bytes | First sample `input[0]` (big-endian) |
| Chunk | `1 + ceil(k * w / 8)` bytes | `1`-byte max bit width `w`, then `k` deltas packed at `w` bits each (last byte zero-padded) |

If all deltas in a chunk are `0` (`w == 0`), the chunk is just that single `0x00` byte.

## Good to Know

- **Can expand noisy data:** The biggest possible `int16_t` delta is `±65535`, which ZigZag encodes to `17` bits. A full chunk of 8 samples breaks even at `15` bits (`16` bytes) and expands at `16`–`17` bits (`17`–`18` bytes).
- **Caller checks buffer size:** `encode` and `decode` don't take an output size or check for `nullptr`. For untrusted bytes, validate the header count, chunk bit widths (`<= 17`), and length first (see [`DOCUMENTATION.md`](DOCUMENTATION.md#edge-cases--safety)).
- **Matching chunk size:** If you change `BITPRESS_CHUNK_SIZE`, both sides must compile with the same value because it isn't stored in the header.
- **Sample limit:** Count is stored in 4 bytes (`uint32_t`).
- **Type:** Only supports `int16_t` arrays.

## Project Layout

```text
bitpress/
├── DOCUMENTATION.md
├── LICENSE
├── README.md
└── bitpress.hpp
```
