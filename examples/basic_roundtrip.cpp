#include "bitpress/bitpress.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <iostream>

namespace {

// Exact upper bound for encoding `sample_count` int16_t values.
// Maximum |delta| between two int16_t values is 65535; ZigZag maps 65535 to
// 131070 (0x1FFFE), which requires 17 bits.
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

}  // namespace

int main() {
  constexpr std::array<int16_t, 16> samples = {
      1000, 1002, 1003, 1005, 1004, 1006, 1008, 1007,
      1009, 1010, 1010, 1011, 1009, 1008, 1007, 1006,
  };

  std::array<uint8_t, worst_case_encoded_size(samples.size())> encoded{};
  std::array<int16_t, samples.size()> decoded{};

  const std::size_t encoded_bytes =
      Bitpress::encode(samples.data(), samples.size(), encoded.data());
  const std::size_t decoded_count =
      Bitpress::decode(encoded.data(), encoded_bytes, decoded.data());

  const bool exact_match = (decoded_count == samples.size()) && (decoded == samples);
  const std::size_t raw_bytes = samples.size() * sizeof(int16_t);
  const double ratio = static_cast<double>(raw_bytes) / static_cast<double>(encoded_bytes);
  const double savings_pct =
      100.0 * (1.0 - static_cast<double>(encoded_bytes) / static_cast<double>(raw_bytes));

  std::cout << "Samples       : " << samples.size() << '\n'
            << "Raw size      : " << raw_bytes << " bytes\n"
            << "Buffer cap    : " << encoded.size() << " bytes (worst-case)\n"
            << "Encoded size  : " << encoded_bytes << " bytes\n"
            << std::fixed << std::setprecision(2)
            << "Ratio         : " << ratio << "x (" << savings_pct << "% smaller)\n"
            << "Round-trip    : " << (exact_match ? "PASS" : "FAIL") << '\n';

  return exact_match ? 0 : 1;
}
