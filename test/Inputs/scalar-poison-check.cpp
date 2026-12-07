#include <cmath>
#include <initializer_list>
#include <limits>
#include <stdint.h>

int8_t scalar_poison_f32_i8(float, int8_t);
uint8_t scalar_poison_f32_u8(float, uint8_t);
int64_t scalar_poison_f32_i64(float, int64_t);
uint64_t scalar_poison_f32_u64(float, uint64_t);
int8_t scalar_poison_f64_i8(double, int8_t);
uint8_t scalar_poison_f64_u8(double, uint8_t);
int64_t scalar_poison_f64_i64(double, int64_t);
uint64_t scalar_poison_f64_u64(double, uint64_t);
int32_t scalar_poison_shl_i32(int32_t, uint64_t, int32_t);
int64_t scalar_poison_shr_i64(int64_t, uint64_t, int64_t);
uint32_t scalar_poison_shr_u32(uint32_t, uint64_t, uint32_t);
int8_t scalar_poison_shl_i8(int8_t, uint32_t, int8_t);

template <typename Float>
static bool checkFloatConversions(int8_t (*signed8)(Float, int8_t),
                                  uint8_t (*unsigned8)(Float, uint8_t),
                                  int64_t (*signed64)(Float, int64_t),
                                  uint64_t (*unsigned64)(Float, uint64_t)) {
  const Float infinity = std::numeric_limits<Float>::infinity();
  const Float nan = std::numeric_limits<Float>::quiet_NaN();
  const Float maximum = std::numeric_limits<Float>::max();
  // The conversion precedes the range guard in CIR. Its poison result may
  // safely be discarded by the invalid branch, which returns the fallback.
  for (Float value : {nan, infinity, -infinity, maximum, -maximum}) {
    if (signed8(value, -7) != -7 || unsigned8(value, 7) != 7 ||
        signed64(value, -7) != -7 || unsigned64(value, 7) != 7)
      return false;
  }

  // Truncation permits fractions below the signed minimum, but not -129.
  if (signed8(Float(-128.75), -7) != INT8_MIN ||
      signed8(Float(-128), -7) != INT8_MIN ||
      signed8(std::nextafter(Float(-129), Float(0)), -7) != INT8_MIN ||
      signed8(Float(-129), -7) != -7 ||
      signed8(std::nextafter(Float(-129), -infinity), -7) != -7 ||
      signed8(std::nextafter(Float(128), Float(0)), -7) != INT8_MAX ||
      signed8(Float(128), -7) != -7 ||
      signed8(std::nextafter(Float(128), infinity), -7) != -7 ||
      signed8(Float(42.75), -7) != 42)
    return false;

  // Unsigned conversions admit (-1, 0), and reject the exact lower boundary.
  if (unsigned8(Float(-0.5), 7) != 0 || unsigned8(Float(-0.0), 7) != 0 ||
      unsigned8(std::nextafter(Float(-1), Float(0)), 7) != 0 ||
      unsigned8(Float(-1), 7) != 7 ||
      unsigned8(std::nextafter(Float(-1), -infinity), 7) != 7 ||
      unsigned8(Float(255.75), 7) != UINT8_MAX ||
      unsigned8(std::nextafter(Float(256), Float(0)), 7) != UINT8_MAX ||
      unsigned8(Float(256), 7) != 7 ||
      unsigned8(std::nextafter(Float(256), infinity), 7) != 7)
    return false;

  // Neither source precision can represent -2^63-1. Rounding that boundary
  // upward must include -2^63, while excluding its next lower source value.
  const Float signedMinimum = -Float(0x1p63);
  const Float signedUpper = Float(0x1p63);
  const Float aboveMinimum = std::nextafter(signedMinimum, Float(0));
  const Float belowSignedUpper = std::nextafter(signedUpper, Float(0));
  if (signed64(signedMinimum, -7) != INT64_MIN ||
      signed64(aboveMinimum, -7) != static_cast<int64_t>(aboveMinimum) ||
      signed64(std::nextafter(signedMinimum, -infinity), -7) != -7 ||
      signed64(belowSignedUpper, -7) !=
          static_cast<int64_t>(belowSignedUpper) ||
      signed64(signedUpper, -7) != -7 ||
      signed64(std::nextafter(signedUpper, infinity), -7) != -7 ||
      signed64(Float(-12.75), -7) != -12)
    return false;

  const Float unsignedUpper = Float(0x1p64);
  const Float belowUnsignedUpper = std::nextafter(unsignedUpper, Float(0));
  if (unsigned64(Float(-0.5), 7) != 0 ||
      unsigned64(std::nextafter(Float(-1), Float(0)), 7) != 0 ||
      unsigned64(Float(-1), 7) != 7 ||
      unsigned64(std::nextafter(Float(-1), -infinity), 7) != 7 ||
      unsigned64(belowUnsignedUpper, 7) !=
          static_cast<uint64_t>(belowUnsignedUpper) ||
      unsigned64(unsignedUpper, 7) != 7 ||
      unsigned64(std::nextafter(unsignedUpper, infinity), 7) != 7 ||
      unsigned64(Float(42.75), 7) != 42)
    return false;
  return true;
}

int main() {
  if (!checkFloatConversions(scalar_poison_f32_i8, scalar_poison_f32_u8,
                             scalar_poison_f32_i64, scalar_poison_f32_u64))
    return 1;
  if (!checkFloatConversions(scalar_poison_f64_i8, scalar_poison_f64_u8,
                             scalar_poison_f64_i64, scalar_poison_f64_u64))
    return 2;

  for (uint64_t count : {UINT64_C(32), UINT64_C(64), UINT64_MAX}) {
    if (scalar_poison_shl_i32(1, count, -7) != -7 ||
        scalar_poison_shr_u32(UINT32_MAX, count, 7) != 7)
      return 3;
  }
  for (uint64_t count : {UINT64_C(64), UINT64_MAX}) {
    if (scalar_poison_shr_i64(-3, count, -7) != -7)
      return 4;
  }
  for (uint32_t count : {8U, 32U, 64U, UINT32_MAX}) {
    if (scalar_poison_shl_i8(1, count, -7) != -7)
      return 5;
  }
  if (scalar_poison_shl_i32(1, 31, -7) != INT32_MIN ||
      scalar_poison_shl_i32(-1, 1, -7) != -2 ||
      scalar_poison_shl_i32(INT32_MIN, 0, -7) != INT32_MIN ||
      scalar_poison_shr_u32(UINT32_MAX, 31, 7) != 1 ||
      scalar_poison_shr_i64(-3, 32, -7) != -1 ||
      scalar_poison_shr_i64(INT64_MIN, 0, -7) != INT64_MIN ||
      scalar_poison_shr_i64(-3, 63, -7) != -1 ||
      scalar_poison_shr_i64(INT64_MAX, 63, -7) != 0)
    return 6;
  // CIR converts a wider count to the shifted value's width before checking
  // whether it is poison. These counts truncate to valid i8 shift amounts.
  if (scalar_poison_shl_i8(1, 256, -7) != 1 ||
      scalar_poison_shl_i8(1, 257, -7) != 2 ||
      scalar_poison_shl_i8(1, 263, -7) != INT8_MIN)
    return 7;
  return 0;
}
