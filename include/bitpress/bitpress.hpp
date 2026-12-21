/*
 * bitpress.hpp - Zero-allocation header-only delta + bit-packing codec
 *
 * Author       : Mehedi Rahman Mahi (mehedirm.mahi@proton.me)
 * Issues       : https://github.com/mechobiral/bitpress/issues
 * License      : MIT
 */

#ifndef BITPRESS_HPP
#define BITPRESS_HPP

#include <cstddef>
#include <cstdint>

#ifndef BITPRESS_CHUNK_SIZE
#define BITPRESS_CHUNK_SIZE 8
#endif // BITPRESS_CHUNK_SIZE

namespace Bitpress {
  // ------------------------------------------------------------
  // Bitpress helper functions
  // ------------------------------------------------------------

  // Compress signed integer to ZigZag encoding
  // https://gist.github.com/mfuerstenau/ba870a29e16536fdbaba
  inline uint32_t zigzag_encode(int32_t n) {
    return (n << 1) ^ (n >> 31);
  }

  // Decompress ZigZag encoded integer back to signed
  inline int32_t zigzag_decode(uint32_t n) {
    return (n >> 1) ^ (-(n & 1));
  }

  // Determine minimum bit width required for a uint32_t integer
#if defined(__GNUC__) || defined(__clang__)
  inline uint8_t bit_width(uint32_t n) {
    return (n == 0) ? 0 : (32 - __builtin_clz(n));
  }

#else
  inline uint8_t bit_width(uint32_t n) {
    uint8_t width = 0;

    while (n > 0) {
      n >>= 1;
      width++;
    }

    return width;
  }

#endif // defined(__GNUCC__) || defined(__clang__)



  // ------------------------------------------------------------
  // Bitpress encoding function
  // ------------------------------------------------------------

  /**
   * @param input       Pointer to the source array of int16_t samples.
   * @param input_size  Number of samples in the input array.
   * @param output      Pointer to the destination byte buffer (must be large
   *                    enough to hold the compressed output).
   * @return size_t     Number of bytes written to output, or 0 if input_size is 0.
   */

  inline size_t encode(const int16_t* input, size_t input_size, uint8_t* output) {
    if (input_size == 0) {
      return 0;
    }

    size_t out_idx = 0;

    // Store count of integers (4 bytes, big-endian)
    output[out_idx++] = (input_size >> 24) & 0xFF;
    output[out_idx++] = (input_size >> 16) & 0xFF;
    output[out_idx++] = (input_size >> 8) & 0xFF;
    output[out_idx++] = input_size & 0xFF;

    // Store first integer as anchor (2 bytes, big-endian)
    output[out_idx++] = (input[0] >> 8) & 0xFF;
    output[out_idx++] = input[0] & 0xFF;

    // 3. Process remaining samples in chunks of BITPRESS_CHUNK_SIZE
    for (size_t i = 1; i < input_size; i += BITPRESS_CHUNK_SIZE) {
      size_t chunk_size = (i + BITPRESS_CHUNK_SIZE <= input_size)
                            ? BITPRESS_CHUNK_SIZE : (input_size - i);

      uint8_t max_bit_width = 0;
      uint32_t temp_chunk[BITPRESS_CHUNK_SIZE];

      for (size_t j = 0; j < chunk_size; j++) {
        int32_t delta = input[i + j] - input[i + j - 1];
        uint32_t del_encoded = zigzag_encode(delta);
        uint8_t cur_bit_width = bit_width(del_encoded);

        if (cur_bit_width > max_bit_width) {
          max_bit_width = cur_bit_width;
        }

        temp_chunk[j] = del_encoded;
      }

      // Each chunk starts with its max bit width (1 byte)
      output[out_idx++] = max_bit_width;

      // Pack all deltas in this chunk side-by-side at exactly max_bit_width bits each
      uint64_t bit_buffer = 0;
      uint8_t bits_in_buffer = 0;

      for (size_t j = 0; j < chunk_size; j++) {
        bit_buffer = (bit_buffer << max_bit_width) | temp_chunk[j];
        bits_in_buffer += max_bit_width;

        while (bits_in_buffer >= 8) {
          bits_in_buffer -= 8;
          output[out_idx++] = (bit_buffer >> bits_in_buffer) & 0xFF;
          bit_buffer &= (bits_in_buffer == 0) ? 0ULL : ((1ULL << bits_in_buffer) - 1ULL);
        }
      }

      if (bits_in_buffer > 0) {
        output[out_idx++] = (bit_buffer << (8 - bits_in_buffer)) & 0xFF;
      }
    }

    return out_idx;
  }



  // ------------------------------------------------------------
  // Bitpress decoding function
  // ------------------------------------------------------------

  /**
   * @param input       Pointer to the compressed source byte buffer.
   * @param input_size  Number of bytes in the input buffer.
   * @param output      Pointer to the destination int16_t array (must be large
   *                    enough to hold the decoded sample count).
   * @return size_t     Number of int16_t samples decoded, or 0 on error/truncation.
   */

  inline size_t decode(const uint8_t* input, size_t input_size, int16_t* output) {
    // Need at least 6 bytes: 4 bytes for count + 2 bytes for the anchor
    if (input_size < 6) {
      return 0;
    }

    size_t in_idx = 0;

    // Read total number of integers
    uint32_t int_count = 0;
    int_count |= (input[in_idx++] << 24);
    int_count |= (input[in_idx++] << 16);
    int_count |= (input[in_idx++] << 8);
    int_count |= input[in_idx++];

    if (int_count == 0) {
      return 0;
    }

    // Read the first integer (anchor, 2 bytes, big-endian)
    uint16_t anchor = (input[in_idx++] << 8);
    anchor |= input[in_idx++];
    output[0] = anchor;

    // Process remaining samples in chunks of BITPRESS_CHUNK_SIZE
    for (size_t i = 1; i < int_count; i += BITPRESS_CHUNK_SIZE) {
      if (in_idx >= input_size) {
        return 0;
      }

      size_t chunk_size = (i + BITPRESS_CHUNK_SIZE <= int_count)
                            ? BITPRESS_CHUNK_SIZE : (int_count - i);

      // Read max bit width for current chunk
      uint8_t max_bit_width = input[in_idx++];
      uint32_t mask = (max_bit_width == 32) ? 0xFFFFFFFF : ((1U << max_bit_width) - 1U);

      uint64_t bit_buffer = 0;
      uint8_t bits_in_buffer = 0;

      for (size_t j = 0; j < chunk_size; j++) {
        while (bits_in_buffer < max_bit_width) {
          if (in_idx >= input_size) {
            return 0; // Truncated data
          }
          bit_buffer = (bit_buffer << 8) | input[in_idx++];
          bits_in_buffer += 8;
        }

        // Extract next delta from the top of the buffered bits
        bits_in_buffer -= max_bit_width;
        uint32_t del_encoded = (bit_buffer >> bits_in_buffer) & mask;

        int32_t delta = zigzag_decode(del_encoded);
        output[i + j] = output[i + j - 1] + delta;
      }
    }

    return int_count;
  }

} // namespace Bitpress

#endif // BITPRESS_HPP
