#include "bitpress/bitpress.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <limits>

namespace {

// Read the declared sample count from the 4-byte big-endian header without
// calling Bitpress::decode(). Useful when validating untrusted input buffers.
bool peek_sample_count(const uint8_t* data, std::size_t size, uint32_t& out_count) {
  if (data == nullptr || size < 6) {
    return false;
  }
  out_count = (static_cast<uint32_t>(data[0]) << 24) |
              (static_cast<uint32_t>(data[1]) << 16) |
              (static_cast<uint32_t>(data[2]) << 8) |
              static_cast<uint32_t>(data[3]);
  return out_count > 0;
}

// Validate framing, bit widths (0..17 for int16_t deltas), and exact byte length
// before passing untrusted bytes to Bitpress::decode().
bool validate_frame(const uint8_t* data, std::size_t size, std::size_t max_samples) {
  uint32_t count = 0;
  if (!peek_sample_count(data, size, count) || count > max_samples) {
    return false;
  }
  std::size_t pos = 6;
  for (std::size_t i = 1; i < count; i += BITPRESS_CHUNK_SIZE) {
    if (pos >= size) {
      return false;
    }
    const uint8_t width = data[pos++];
    if (width > 17) {
      return false;
    }
    const std::size_t chunk_samples =
        (i + BITPRESS_CHUNK_SIZE <= count) ? BITPRESS_CHUNK_SIZE : (count - i);
    const std::size_t payload_bytes =
        (chunk_samples * static_cast<std::size_t>(width) + 7) / 8;
    if (payload_bytes > size - pos) {
      return false;
    }
    pos += payload_bytes;
  }
  return pos == size;
}

void report(const char* name, bool ok) {
  std::cout << (ok ? "[PASS] " : "[FAIL] ") << name << '\n';
}

}  // namespace

int main() {
  bool all_ok = true;

  // 1. Empty input: encode returns 0 without writing output.
  {
    std::array<uint8_t, 6> out{};
    const int16_t dummy = 0;
    const std::size_t n = Bitpress::encode(&dummy, 0, out.data());
    const bool ok = (n == 0);
    report("Empty input returns 0 bytes", ok);
    all_ok = all_ok && ok;
  }

  // 2. Single sample: 4-byte count + 2-byte anchor, zero chunks.
  {
    const std::array<int16_t, 1> in = {-12345};
    std::array<uint8_t, 6> enc{};
    std::array<int16_t, 1> dec{};
    const std::size_t n = Bitpress::encode(in.data(), in.size(), enc.data());
    const std::size_t got = Bitpress::decode(enc.data(), n, dec.data());
    const bool ok = (n == 6) && (got == 1) && (dec == in);
    report("Single sample encodes to 6 bytes and round-trips", ok);
    all_ok = all_ok && ok;
  }

  // 3. Constant signal: every chunk has max_bit_width == 0 (1 byte per chunk).
  {
    std::array<int16_t, 17> in{};
    in.fill(42);
    std::array<uint8_t, 64> enc{};
    std::array<int16_t, 17> dec{};
    const std::size_t n = Bitpress::encode(in.data(), in.size(), enc.data());
    const std::size_t got = Bitpress::decode(enc.data(), n, dec.data());
    const bool ok = (n == 8) && (enc[6] == 0) && (enc[7] == 0) &&
                    (got == in.size()) && (dec == in);
    report("Constant 17-sample signal compresses 34B -> 8B (0-bit chunks)", ok);
    all_ok = all_ok && ok;
  }

  // 4. Extreme alternating int16_t values: |delta| = 65535 -> 17-bit ZigZag.
  {
    constexpr int16_t lo = std::numeric_limits<int16_t>::min();
    constexpr int16_t hi = std::numeric_limits<int16_t>::max();
    const std::array<int16_t, 9> in = {lo, hi, lo, hi, lo, hi, lo, hi, lo};
    std::array<uint8_t, 24> enc{};
    std::array<int16_t, 9> dec{};
    const std::size_t n = Bitpress::encode(in.data(), in.size(), enc.data());
    const std::size_t got = Bitpress::decode(enc.data(), n, dec.data());
    const bool ok = (n == 24) && (enc[6] == 17) && (got == in.size()) && (dec == in);
    report("Extreme alternating signal expands 18B -> 24B (17-bit chunk)", ok);
    all_ok = all_ok && ok;
  }

  // 5. Defensive header peek and frame validation before decode.
  {
    const std::array<int16_t, 5> in = {10, 12, 11, 13, 14};
    std::array<uint8_t, 32> enc{};
    const std::size_t n = Bitpress::encode(in.data(), in.size(), enc.data());
    uint32_t declared = 0;
    const bool valid = validate_frame(enc.data(), n, 16);
    const bool peek_ok = peek_sample_count(enc.data(), n, declared) && (declared == 5);
    // Reject truncated frame before decode and verify decode() also returns 0.
    const bool reject_trunc_validate = !validate_frame(enc.data(), n - 1, 16);
    std::array<int16_t, 16> dec{};
    const bool reject_short_header = (Bitpress::decode(enc.data(), 5, dec.data()) == 0);
    const bool reject_trunc_decode = (Bitpress::decode(enc.data(), n - 1, dec.data()) == 0);
    const bool ok = valid && peek_ok && reject_trunc_validate &&
                    reject_short_header && reject_trunc_decode;
    report("Frame validation and truncation rejection behave as documented", ok);
    all_ok = all_ok && ok;
  }

  // 6. Reject out-of-range bit width (> 17) when validating untrusted frames.
  {
    const std::array<uint8_t, 8> bad_frame = {0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 33, 0x00};
    const bool ok = !validate_frame(bad_frame.data(), bad_frame.size(), 16);
    report("Validator rejects corrupted bit_width > 17 before decode()", ok);
    all_ok = all_ok && ok;
  }

  return all_ok ? 0 : 1;
}
