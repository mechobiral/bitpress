#include "bitpress/bitpress.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <iostream>

namespace {

constexpr std::size_t worst_case_encoded_size(std::size_t sample_count) {
  if (sample_count == 0) {
    return 0;
  }
  const std::size_t delta_count = sample_count - 1;
  const std::size_t full_chunks = delta_count / BITPRESS_CHUNK_SIZE;
  const std::size_t remainder = delta_count % BITPRESS_CHUNK_SIZE;
  const std::size_t full_chunk_max = 1 + (BITPRESS_CHUNK_SIZE * 17 + 7) / 8;
  const std::size_t rem_chunk_max =
      (remainder == 0) ? 0 : (1 + (remainder * 17 + 7) / 8);
  return 6 + full_chunks * full_chunk_max + rem_chunk_max;
}

std::size_t chunk_byte_length(std::size_t chunk_samples, uint8_t bit_width) {
  return 1 + (chunk_samples * static_cast<std::size_t>(bit_width) + 7) / 8;
}

}  // namespace

int main() {
  // 65 samples = 1 anchor + 8 full chunks of 8 deltas each.
  // Models a fixed-point temperature/IMU sensor stream (e.g., centidegrees C):
  //   Chunks 0-1: constant plateau (0-bit deltas)
  //   Chunks 2-4: gradual drift (small deltas)
  //   Chunk  5  : single transient spike (isolated wide chunk)
  //   Chunks 6-7: calm recovery (small deltas)
  constexpr std::array<int16_t, 65> telemetry = {
      // Anchor
      2350,
      // Chunk 0: constant plateau
      2350, 2350, 2350, 2350, 2350, 2350, 2350, 2350,
      // Chunk 1: constant plateau
      2350, 2350, 2350, 2350, 2350, 2350, 2350, 2350,
      // Chunk 2: slow upward drift (deltas: +1..+2)
      2351, 2352, 2354, 2355, 2356, 2358, 2359, 2360,
      // Chunk 3: slow oscillation (deltas: -2..+2)
      2361, 2360, 2358, 2359, 2361, 2363, 2362, 2361,
      // Chunk 4: slow downward drift (deltas: -3..0)
      2359, 2356, 2354, 2354, 2352, 2351, 2350, 2349,
      // Chunk 5: transient spike (+500 then -498 back to baseline)
      2349, 2849, 2351, 2350, 2350, 2351, 2350, 2350,
      // Chunk 6: calm recovery (deltas: -1..+1)
      2351, 2351, 2350, 2349, 2349, 2350, 2350, 2351,
      // Chunk 7: calm recovery (deltas: -1..+1)
      2351, 2350, 2350, 2350, 2349, 2350, 2350, 2350,
  };

  std::array<uint8_t, worst_case_encoded_size(telemetry.size())> encoded{};
  std::array<int16_t, telemetry.size()> decoded{};

  const std::size_t encoded_bytes =
      Bitpress::encode(telemetry.data(), telemetry.size(), encoded.data());
  const std::size_t decoded_count =
      Bitpress::decode(encoded.data(), encoded_bytes, decoded.data());

  const bool exact_match = (decoded_count == telemetry.size()) && (decoded == telemetry);
  const std::size_t raw_bytes = telemetry.size() * sizeof(int16_t);

  std::cout << "Header: 6 bytes (4-byte count + 2-byte anchor)\n";
  std::cout << "Chunk | Samples | Max Width (bits) | Encoded Bytes | Raw Bytes\n";
  std::cout << "------+---------+------------------+---------------+----------\n";

  std::size_t offset = 6;
  std::size_t chunk_idx = 0;
  for (std::size_t i = 1; i < telemetry.size(); i += BITPRESS_CHUNK_SIZE) {
    const std::size_t count =
        (i + BITPRESS_CHUNK_SIZE <= telemetry.size()) ? BITPRESS_CHUNK_SIZE
                                                      : (telemetry.size() - i);
    const uint8_t width = encoded[offset];
    const std::size_t bytes = chunk_byte_length(count, width);
    std::cout << std::setw(5) << chunk_idx++ << " | "
              << std::setw(7) << count << " | "
              << std::setw(16) << static_cast<unsigned>(width) << " | "
              << std::setw(13) << bytes << " | "
              << std::setw(9) << (count * sizeof(int16_t)) << '\n';
    offset += bytes;
  }

  const double ratio = static_cast<double>(raw_bytes) / static_cast<double>(encoded_bytes);
  const double savings_pct =
      100.0 * (1.0 - static_cast<double>(encoded_bytes) / static_cast<double>(raw_bytes));

  std::cout << "\nTotal raw     : " << raw_bytes << " bytes\n"
            << "Total encoded : " << encoded_bytes << " bytes\n"
            << std::fixed << std::setprecision(2)
            << "Ratio         : " << ratio << "x (" << savings_pct << "% smaller)\n"
            << "Round-trip    : " << (exact_match ? "PASS" : "FAIL") << '\n';

  return exact_match ? 0 : 1;
}
