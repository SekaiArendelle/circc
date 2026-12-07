/* Independent hardcoded array-initializer semantic oracles. Compile in the
 * same C/C++ mode as the generated source, with ordinary selected-output
 * linkage. Check object representation with memcpy to avoid aliasing UB.
 */
#include <assert.h>
#include <stdint.h>
#include <string.h>
#if !defined(__cplusplus) && __STDC_VERSION__ < 202311L
#include <stdbool.h>
#endif

int32_t ainit_full(int32_t delta);
int32_t ainit_partial(int32_t delta);
int32_t ainit_empty(int32_t delta);
int32_t ainit_natural(int32_t delta);
int32_t ainit_stride5(int32_t delta);
int32_t ainit_bool16(void);
int32_t ainit_float4(void);
int32_t ainit_double2(void);
int32_t ainit_tokens(void);
int32_t ainit_globals(int32_t delta);
int32_t ainit_long_suffix(void);
int32_t ainit_dynamic(int32_t seed);
int32_t ainit_repeat(int32_t count);
int32_t ainit_unrelated(int32_t selector);
extern int32_t ainit_global_mut[4];
extern const int32_t ainit_global_const[4];
extern int32_t ainit_global_natural[2];
extern int32_t ainit_global_empty[4];
extern bool ainit_global_bool[16];
extern float ainit_global_f32[4];
extern double ainit_global_f64[2];
extern const int64_t ainit_global_i64[2];
extern uint64_t ainit_global_u64[2];
extern int8_t ainit_global_i8[3];
extern uint8_t ainit_global_u8[3];
extern int16_t ainit_global_i16[3];
extern uint16_t ainit_global_u16[3];
extern uint32_t ainit_global_u32[3];
extern int32_t ainit_global_i32_limits[3];
extern float ainit_global_f32_precision[4];
extern double ainit_global_f64_precision[4];

static int32_t nextTag;
static int32_t initializerCalls;
static int32_t dynamicChecks;

void ainit_probe_i32(int32_t *base, int32_t count, int32_t alignment) {
  assert(count >= 2);
  assert(alignment == 4 || alignment == 16);
  assert((uintptr_t)base % (uintptr_t)alignment == 0);
  /* Both addresses are live elements of the SAME native int32_t array. */
  assert((uintptr_t)&base[1] - (uintptr_t)&base[0] == 4);
  assert(base + count - base == count);
  assert(sizeof(*base) == 4);
}

void ainit_check_bool16(bool *base) {
  int32_t index;
  assert((uintptr_t)base % 16 == 0);
  assert(base[0]);
  assert(!base[1]);
  assert(base[2]);
  assert(base[3]);
  for (index = 4; index < 16; ++index)
    assert(!base[index]);
}

void ainit_check_f32(float *base) {
  uint32_t bits;
  assert((uintptr_t)base % 16 == 0);
  assert(sizeof(float) == sizeof(uint32_t));
  /* memcpy reads object representation without a pointer reinterpretation. */
  memcpy(&bits, &base[0], sizeof(bits));
  assert(bits == UINT32_C(0x80000000));
  assert(base[1] == 1.5f);
  memcpy(&bits, &base[2], sizeof(bits));
  assert(bits == UINT32_C(0));
  memcpy(&bits, &base[3], sizeof(bits));
  assert(bits == UINT32_C(0));
}

void ainit_check_f64(double *base) {
  uint64_t bits;
  assert((uintptr_t)base % 16 == 0);
  assert(sizeof(double) == sizeof(uint64_t));
  memcpy(&bits, &base[0], sizeof(bits));
  assert(bits == UINT64_C(0x8000000000000000));
  memcpy(&bits, &base[1], sizeof(bits));
  assert(bits == UINT64_C(0));
}

int32_t ainit_next(int32_t tag, int32_t seed) {
  assert(tag == nextTag);
  ++nextTag;
  ++initializerCalls;
  return seed + tag;
}

void ainit_check_dynamic(int32_t *base, int32_t firstTag, int32_t explicitCount,
                         int32_t seed) {
  int32_t index;
  ainit_probe_i32(base, 4, 16);
  assert(firstTag == 1 || firstTag == 5 || firstTag == 7 || firstTag == 11);
  assert(explicitCount == 2 || explicitCount == 4);
  for (index = 0; index < explicitCount; ++index)
    assert(base[index] == seed + firstTag + index);
  for (; index < 4; ++index)
    assert(base[index] == 0);
  ++dynamicChecks;
}

int main(void) {
  int32_t index;
  assert(sizeof(void *) == 8);
  assert(sizeof(uintptr_t) == 8);
  assert(sizeof(int32_t) == 4);
  assert(sizeof(ainit_global_mut) == 16);
  assert(sizeof(ainit_global_natural) == 8);
  assert((uintptr_t)ainit_global_mut % 16 == 0);
  assert((uintptr_t)ainit_global_const % 16 == 0);
  assert((uintptr_t)ainit_global_i64 % 16 == 0);
  assert((uintptr_t)ainit_global_u64 % 16 == 0);
  assert((uintptr_t)ainit_global_natural % 4 == 0);
  assert((uintptr_t)ainit_global_empty % 16 == 0);
  for (index = 0; index < 4; ++index)
    assert(ainit_global_empty[index] == 0);
  assert(ainit_global_mut[0] == 1);
  assert(ainit_global_mut[1] == 2);
  assert(ainit_global_mut[2] == 3);
  assert(ainit_global_mut[3] == 4);
  assert(ainit_global_const[0] == 9);
  assert(ainit_global_const[1] == -8);
  assert(ainit_global_const[2] == 0);
  assert(ainit_global_const[3] == 0);
  assert(ainit_global_natural[0] == -3);
  assert(ainit_global_natural[1] == 6);
  assert(ainit_global_i64[0] == (-INT64_C(9223372036854775807) - 1));
  assert(ainit_global_i64[1] == 17);
  assert(ainit_global_u64[0] == UINT64_C(9223372036854775808));
  assert(ainit_global_u64[1] == UINT64_C(18446744073709551615));
  ainit_check_bool16(ainit_global_bool);
  ainit_check_f32(ainit_global_f32);
  ainit_check_f64(ainit_global_f64);
  assert(ainit_global_i8[0] == INT8_MIN);
  assert(ainit_global_i8[1] == 0);
  assert(ainit_global_i8[2] == INT8_MAX);
  assert(ainit_global_u8[0] == 0);
  assert(ainit_global_u8[1] == 128);
  assert(ainit_global_u8[2] == UINT8_MAX);
  assert(ainit_global_i16[0] == INT16_MIN);
  assert(ainit_global_i16[1] == 0);
  assert(ainit_global_i16[2] == INT16_MAX);
  assert(ainit_global_u16[0] == 0);
  assert(ainit_global_u16[1] == UINT16_C(32768));
  assert(ainit_global_u16[2] == UINT16_MAX);
  assert(ainit_global_u32[0] == 0);
  assert(ainit_global_u32[1] == UINT32_C(2147483648));
  assert(ainit_global_u32[2] == UINT32_MAX);
  assert(ainit_global_i32_limits[0] == INT32_MIN);
  assert(ainit_global_i32_limits[1] == 0);
  assert(ainit_global_i32_limits[2] == INT32_MAX);
  assert((uintptr_t)ainit_global_f32_precision % 16 == 0);
  assert((uintptr_t)ainit_global_f64_precision % 16 == 0);
  {
    const uint32_t expectedFloat[] = {
        UINT32_C(0x3dcccccd), UINT32_C(0x3dccccce), UINT32_C(0xbdcccccd), 0};
    const uint64_t expectedDouble[] = {UINT64_C(0x3fb999999999999a),
                                       UINT64_C(0x3fb999999999999b),
                                       UINT64_C(0xbfb999999999999a), 0};
    for (index = 0; index < 4; ++index) {
      uint32_t floatBits;
      uint64_t doubleBits;
      memcpy(&floatBits, &ainit_global_f32_precision[index], sizeof(floatBits));
      memcpy(&doubleBits, &ainit_global_f64_precision[index],
             sizeof(doubleBits));
      assert(floatBits == expectedFloat[index]);
      assert(doubleBits == expectedDouble[index]);
    }
  }

  assert(ainit_full(0) == 4321);
  assert(ainit_full(3) == 4351);
  assert(ainit_full(-2) == 4301);
  assert(ainit_partial(0) == 21);
  assert(ainit_partial(3) == 321);
  assert(ainit_partial(-2) == -179);
  assert(ainit_empty(0) == 0);
  assert(ainit_empty(3) == 3000);
  assert(ainit_empty(-2) == -2000);
  assert(ainit_natural(0) == 97);
  assert(ainit_natural(-5) == 92);
  assert(ainit_stride5(0) == 12365);
  assert(ainit_stride5(2) == 32365);
  assert(ainit_stride5(-1) == 2365);
  assert(ainit_bool16() == 79);
  assert(ainit_bool16() == 79);
  assert(ainit_float4() == 5);
  assert(ainit_float4() == 5);
  assert(ainit_double2() == 5);
  assert(ainit_double2() == 5);
  assert(ainit_tokens() == 4);
  assert(ainit_tokens() == 4);
  assert(ainit_long_suffix() == 79);
  assert(ainit_long_suffix() == 79);

  assert(ainit_globals(3) == 17);
  assert(ainit_global_mut[1] == 5);
  assert(ainit_globals(-5) == 12);
  assert(ainit_global_mut[1] == 0);
  assert(ainit_globals(0) == 12);
  assert(ainit_global_mut[0] == 1);
  assert(ainit_global_mut[2] == 3);
  assert(ainit_global_mut[3] == 4);
  assert(ainit_global_const[0] == 9);
  assert(ainit_global_const[1] == -8);
  assert(ainit_global_const[2] == 0);
  assert(ainit_global_const[3] == 0);

  nextTag = 1;
  initializerCalls = 0;
  dynamicChecks = 0;
  assert(ainit_dynamic(0) == 78);
  assert(nextTag == 13 && initializerCalls == 12 && dynamicChecks == 4);
  nextTag = 1;
  initializerCalls = 0;
  dynamicChecks = 0;
  assert(ainit_dynamic(3) == 114);
  assert(nextTag == 13 && initializerCalls == 12 && dynamicChecks == 4);
  nextTag = 1;
  initializerCalls = 0;
  dynamicChecks = 0;
  assert(ainit_dynamic(-2) == 54);
  assert(nextTag == 13 && initializerCalls == 12 && dynamicChecks == 4);

  assert(ainit_repeat(0) == 0);
  assert(ainit_repeat(1) == 3);
  assert(ainit_repeat(4) == 12);
  assert(ainit_repeat(4) == 12);
  assert(ainit_unrelated(-1) == 22);
  assert(ainit_unrelated(0) == 22);
  assert(ainit_unrelated(1) == 11);
  for (index = 0; index < 16; ++index)
    assert(ainit_global_bool[index] ==
           (index == 0 || index == 2 || index == 3));
  return 0;
}
