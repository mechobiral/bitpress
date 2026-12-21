#include "bitpress/bitpress.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <iostream>

int main() {
  const std::array<int16_t, 4> input = {100, 86, 0, 101};

  // Exact worst-case buffer size for N = 4: 6-byte header + 1 partial chunk (1 + ceil(3 * 17 / 8))
  std::array<uint8_t, 14> encoded{};
  std::array<int16_t, input.size()> decoded{};

  const std::size_t encoded_bytes =
      Bitpress::encode(input.data(), input.size(), encoded.data());
  const std::size_t decoded_count =
      Bitpress::decode(encoded.data(), encoded_bytes, decoded.data());

  const bool ok = (decoded_count == input.size()) && (decoded == input);

  std::cout << "Input (" << (input.size() * sizeof(int16_t)) << " raw bytes): ";
  for (std::size_t i = 0; i < input.size(); ++i) {
    if (i > 0) std::cout << ", ";
    std::cout << input[i];
  }
  std::cout << '\n';

  std::cout << "Encoded (" << encoded_bytes << " bytes, big-endian hex): ";
  for (std::size_t i = 0; i < encoded_bytes; ++i) {
    if (i > 0) std::cout << ' ';
    std::cout << std::uppercase << std::hex << std::setw(2) << std::setfill('0')
              << static_cast<unsigned>(encoded[i]);
  }
  std::cout << std::dec << std::setfill(' ') << '\n';

  std::cout << "Decoded (" << decoded_count << " samples): ";
  for (std::size_t i = 0; i < decoded_count; ++i) {
    if (i > 0) std::cout << ", ";
    std::cout << decoded[i];
  }
  std::cout << '\n';

  std::cout << "Round-trip check: " << (ok ? "PASS" : "FAIL") << '\n';
  return ok ? 0 : 1;
}
