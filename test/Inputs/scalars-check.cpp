#include <cmath>
#include <initializer_list>
#include <limits>
#include <stdint.h>

int8_t scalar_add_i8(int8_t, int8_t);
int16_t scalar_add_i16(int16_t, int16_t);
int32_t scalar_add_i32(int32_t, int32_t);
int64_t scalar_add_i64(int64_t, int64_t);
int32_t scalar_sub_i32(int32_t, int32_t);
int16_t scalar_mul_i16(int16_t, int16_t);
int32_t scalar_mul_i32(int32_t, int32_t);
uint16_t scalar_add_u16(uint16_t, uint16_t);
uint16_t scalar_sub_u16(uint16_t, uint16_t);
uint16_t scalar_mul_u16(uint16_t, uint16_t);
uint64_t scalar_mul_u64(uint64_t, uint64_t);
int32_t scalar_inc_i32(int32_t);
int32_t scalar_dec_i32(int32_t);
int32_t scalar_minus_i32(int32_t);
int64_t scalar_minus_i64(int64_t);
uint16_t scalar_not_u16(uint16_t);
int32_t scalar_flags(int32_t, int32_t);
int32_t scalar_div_i32(int32_t, int32_t);
int32_t scalar_rem_i32(int32_t, int32_t);
uint32_t scalar_div_u32(uint32_t, uint32_t);
uint32_t scalar_rem_u32(uint32_t, uint32_t);
int32_t scalar_bits(int32_t, int32_t, int32_t);
bool scalar_bool_and(bool, bool);
bool scalar_bool_or(bool, bool);
bool scalar_bool_xor(bool, bool);
bool scalar_bool_not(bool);
float scalar_float_f32(float, float, float);
double scalar_float_f64(double, double, double);
bool scalar_eq_i32(int32_t, int32_t);
bool scalar_ne_i32(int32_t, int32_t);
bool scalar_lt_i32(int32_t, int32_t);
bool scalar_le_i32(int32_t, int32_t);
bool scalar_gt_i32(int32_t, int32_t);
bool scalar_ge_i32(int32_t, int32_t);
bool scalar_eq_f64(double, double);
bool scalar_ne_f64(double, double);
bool scalar_lt_f64(double, double);
bool scalar_le_f64(double, double);
bool scalar_gt_f64(double, double);
bool scalar_ge_f64(double, double);
bool scalar_lt_u32(uint32_t, uint32_t);
bool scalar_eq_u32(uint32_t, uint32_t);
bool scalar_ne_u32(uint32_t, uint32_t);
bool scalar_le_u32(uint32_t, uint32_t);
bool scalar_gt_u32(uint32_t, uint32_t);
bool scalar_ge_u32(uint32_t, uint32_t);
bool scalar_eq_p(int32_t *, int32_t *);
int8_t scalar_shr_i8(int8_t, uint32_t);
int32_t scalar_shr_i32(int32_t, uint32_t);
int64_t scalar_shr_i64(int64_t, uint32_t);
int64_t scalar_shl_i64(int64_t, int8_t);
uint64_t scalar_shr_u64(uint64_t, int8_t);
uint16_t scalar_shr_u16(uint16_t, uint32_t);
uint32_t scalar_shr_u32(uint32_t, uint32_t);
int8_t scalar_shl_i8(int8_t, uint32_t);
int32_t scalar_shl_i32(int32_t, uint32_t);
uint16_t scalar_shl_u16(uint16_t, uint32_t);
int8_t scalar_cast_i32_i8(int32_t);
uint8_t scalar_cast_i32_u8(int32_t);
int64_t scalar_cast_u32_i64(uint32_t);
int64_t scalar_cast_u64_i64(uint64_t);
uint64_t scalar_cast_i32_u64(int32_t);
int64_t scalar_cast_i8_i64(int8_t);
int16_t scalar_cast_i64_i16(int64_t);
float scalar_cast_f64_f32(double);
double scalar_cast_f32_f64(float);
float scalar_cast_i32_f32(int32_t);
double scalar_cast_u32_f64(uint32_t);
int32_t scalar_cast_f64_i32(double);
uint16_t scalar_cast_f64_u16(double);
bool scalar_cast_i32_b(int32_t);
bool scalar_cast_f64_b(double);
bool scalar_cast_f32_b(float);
int8_t scalar_cast_b_i8(bool);
uint64_t scalar_cast_b_u64(bool);
float scalar_cast_b_f32(bool);
double scalar_cast_b_f64(bool);
bool scalar_cast_p_b(int32_t *);
int32_t scalar_snapshot(int32_t *, int32_t);
int32_t scalar_calls();
bool scalar_overflow_compare(int32_t);

static int32_t ScalarTicks = 0;
int32_t scalar_tick() { return ++ScalarTicks; }

int main() {
  // Signed overflow must remain modular even under optimization.
  if (scalar_add_i8(INT8_MAX, 1) != INT8_MIN ||
      scalar_add_i16(INT16_MAX, 1) != INT16_MIN ||
      scalar_add_i32(INT32_MAX, 1) != INT32_MIN ||
      scalar_add_i64(INT64_MAX, 1) != INT64_MIN ||
      scalar_add_i32(INT32_MIN, -1) != INT32_MAX ||
      scalar_sub_i32(INT32_MIN, 1) != INT32_MAX ||
      scalar_mul_i16(INT16_MAX, 2) != -2 || scalar_mul_i32(INT32_MAX, 2) != -2)
    return 1;
  if (scalar_inc_i32(INT32_MAX) != INT32_MIN ||
      scalar_dec_i32(INT32_MIN) != INT32_MAX ||
      scalar_minus_i32(INT32_MIN) != INT32_MIN ||
      scalar_minus_i64(INT64_MIN) != INT64_MIN ||
      scalar_minus_i32(123) != -123 || scalar_flags(6, 7) != -42)
    return 2;

  // Both operands of the narrow multiply would promote to signed int.
  if (scalar_mul_u16(UINT16_MAX, UINT16_MAX) != 1 ||
      scalar_mul_u16(60000, 60000) != 41984 || scalar_mul_u16(32768, 2) != 0 ||
      scalar_add_u16(UINT16_MAX, 1) != 0 ||
      scalar_sub_u16(0, 1) != UINT16_MAX ||
      scalar_mul_u64(UINT64_MAX, 2) != UINT64_MAX - 1 ||
      scalar_not_u16(0) != UINT16_MAX || scalar_not_u16(UINT16_MAX) != 0)
    return 3;
  if (scalar_div_i32(-17, 5) != -3 || scalar_rem_i32(-17, 5) != -2 ||
      scalar_div_i32(17, -5) != -3 || scalar_rem_i32(17, -5) != 2 ||
      scalar_div_u32(UINT32_MAX, 2) != UINT32_MAX / 2 ||
      scalar_rem_u32(UINT32_MAX, 2) != 1)
    return 4;
  if (scalar_bits(-123, 0x55aa, 0x1200) !=
      ~(((-123 & 0x55aa) | 0x1200) ^ 0x55aa))
    return 5;
  for (unsigned a = 0; a != 2; ++a) {
    if (scalar_bool_not(a) != !a)
      return 6;
    for (unsigned b = 0; b != 2; ++b) {
      if (scalar_bool_and(a, b) != bool(a & b) ||
          scalar_bool_or(a, b) != bool(a | b) ||
          scalar_bool_xor(a, b) != bool(a ^ b))
        return 7;
    }
  }

  // Exercise every predicate, particularly the distinct CIR/EmitC enum order.
  for (int32_t a : {INT32_MIN, -1, 0, 1, INT32_MAX}) {
    for (int32_t b : {INT32_MIN, -1, 0, 1, INT32_MAX}) {
      if (scalar_eq_i32(a, b) != (a == b) || scalar_ne_i32(a, b) != (a != b) ||
          scalar_lt_i32(a, b) != (a < b) || scalar_le_i32(a, b) != (a <= b) ||
          scalar_gt_i32(a, b) != (a > b) || scalar_ge_i32(a, b) != (a >= b))
        return 8;
    }
  }
  for (uint32_t a : {0U, 1U, UINT32_MAX}) {
    for (uint32_t b : {0U, 1U, UINT32_MAX}) {
      if (scalar_eq_u32(a, b) != (a == b) || scalar_ne_u32(a, b) != (a != b) ||
          scalar_lt_u32(a, b) != (a < b) || scalar_le_u32(a, b) != (a <= b) ||
          scalar_gt_u32(a, b) != (a > b) || scalar_ge_u32(a, b) != (a >= b))
        return 9;
    }
  }
  double nan = std::numeric_limits<double>::quiet_NaN();
  for (double a : {-2.0, -0.0, 0.0, 3.0, nan}) {
    for (double b : {-2.0, -0.0, 0.0, 3.0, nan}) {
      if (scalar_eq_f64(a, b) != (a == b) || scalar_ne_f64(a, b) != (a != b) ||
          scalar_lt_f64(a, b) != (a < b) || scalar_le_f64(a, b) != (a <= b) ||
          scalar_gt_f64(a, b) != (a > b) || scalar_ge_f64(a, b) != (a >= b))
        return 10;
    }
  }
  int32_t object = 0;
  int32_t other = 0;
  if (!scalar_eq_p(&object, &object) || scalar_eq_p(&object, &other) ||
      scalar_eq_p(&object, nullptr) || !scalar_eq_p(nullptr, nullptr))
    return 11;

  // Arithmetic right shift rounds down, including negative odd operands.
  if (scalar_shr_i8(-3, 1) != -2 || scalar_shr_i8(INT8_MIN, 7) != -1 ||
      scalar_shr_i8(INT8_MIN, 0) != INT8_MIN || scalar_shr_i8(127, 7) != 0 ||
      scalar_shr_i32(-3, 1) != -2 || scalar_shr_i32(INT32_MIN, 31) != -1 ||
      scalar_shr_i32(INT32_MIN, 0) != INT32_MIN ||
      scalar_shr_i32(INT32_MAX, 31) != 0 || scalar_shr_i64(-3, 1) != -2 ||
      scalar_shr_i64(INT64_MIN, 63) != -1 ||
      scalar_shr_i64(INT64_MIN, 0) != INT64_MIN ||
      scalar_shr_i64(INT64_MAX, 63) != 0)
    return 12;
  if (scalar_shr_u16(UINT16_MAX, 15) != 1 ||
      scalar_shr_u32(UINT32_MAX, 31) != 1 || scalar_shl_i8(1, 7) != INT8_MIN ||
      scalar_shl_i32(1, 31) != INT32_MIN || scalar_shl_i32(-1, 1) != -2 ||
      scalar_shl_i64(1, 63) != INT64_MIN || scalar_shl_i64(-1, 1) != -2 ||
      scalar_shr_u64(UINT64_MAX, 63) != 1 ||
      scalar_shr_u64(UINT64_MAX, 0) != UINT64_MAX ||
      scalar_shl_u16(UINT16_MAX, 1) != UINT16_MAX - 1 ||
      scalar_shl_u16(32768, 15) != 0)
    return 13;
  // The pinned CIR lowering first truncates a wider count to the value width.
  if (scalar_shr_i8(-3, 257) != -2 || scalar_shl_i8(1, 263) != INT8_MIN ||
      scalar_shr_u16(UINT16_MAX, 65551) != 1)
    return 14;

  if (scalar_float_f32(8.0f, 2.0f, 4.0f) != -3.0f ||
      scalar_float_f64(8.0, 2.0, 4.0) != -3.0 ||
      !std::signbit(scalar_float_f64(1.0, 0.0, 1.0)))
    return 15;
  if (scalar_cast_i32_i8(255) != -1 || scalar_cast_i32_i8(128) != INT8_MIN ||
      scalar_cast_i32_i8(-129) != INT8_MAX ||
      scalar_cast_i32_u8(-1) != UINT8_MAX ||
      scalar_cast_u32_i64(UINT32_MAX) != INT64_C(4294967295) ||
      scalar_cast_u64_i64(UINT64_MAX) != -1 ||
      scalar_cast_u64_i64(UINT64_C(1) << 63) != INT64_MIN ||
      scalar_cast_u64_i64(INT64_MAX) != INT64_MAX ||
      scalar_cast_i32_u64(-1) != UINT64_MAX ||
      scalar_cast_i32_u64(INT32_MIN) != UINT64_MAX - INT32_MAX ||
      scalar_cast_i8_i64(-1) != -1 ||
      scalar_cast_i8_i64(INT8_MIN) != INT8_MIN ||
      scalar_cast_i64_i16(INT64_C(65535)) != -1 ||
      scalar_cast_i64_i16(INT64_MIN) != 0)
    return 16;
  if (scalar_cast_f64_f32(1.5) != 1.5f ||
      scalar_cast_f32_f64(-1.25f) != -1.25 ||
      scalar_cast_i32_f32(-123) != -123.0f ||
      scalar_cast_u32_f64(UINT32_MAX) != 4294967295.0 ||
      scalar_cast_f64_i32(-12.75) != -12 ||
      scalar_cast_f64_u16(65535.75) != 65535)
    return 17;
  if (scalar_cast_i32_b(0) || !scalar_cast_i32_b(-1) ||
      scalar_cast_f64_b(0.0) || scalar_cast_f64_b(-0.0) ||
      !scalar_cast_f64_b(-1.25) || !scalar_cast_f64_b(nan) ||
      !scalar_cast_f64_b(std::numeric_limits<double>::infinity()) ||
      scalar_cast_f32_b(0.0f) || scalar_cast_f32_b(-0.0f) ||
      !scalar_cast_f32_b(-2.5f) ||
      !scalar_cast_f32_b(std::numeric_limits<float>::quiet_NaN()) ||
      scalar_cast_b_i8(false) != 0 || scalar_cast_b_i8(true) != 1 ||
      scalar_cast_b_u64(false) != 0 || scalar_cast_b_u64(true) != 1 ||
      scalar_cast_b_f32(false) != 0.0f || scalar_cast_b_f32(true) != 1.0f ||
      scalar_cast_b_f64(false) != 0.0 || scalar_cast_b_f64(true) != 1.0 ||
      scalar_cast_p_b(nullptr) || !scalar_cast_p_b(&object))
    return 18;

  object = 40;
  if (scalar_snapshot(&object, 2) != 42 || object != 2)
    return 19;
  object = INT32_MAX;
  if (scalar_snapshot(&object, 1) != INT32_MIN || object != 1)
    return 19;
  if (scalar_calls() != 4 || ScalarTicks != 2)
    return 20;
  // Direct signed increment could let -O2 fold this comparison to false.
  if (!scalar_overflow_compare(INT32_MAX) || scalar_overflow_compare(0))
    return 21;
  return 0;
}
