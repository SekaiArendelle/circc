/* Byte-string runtime oracle shared by handwritten and frontend fixtures.
 * Intended destination: test/Inputs/strings-check.c.
 * Both handwritten CIR and ordinary C++ frontend use these exact exports.
 * STRINGS_HANDWRITTEN adds guaranteed distinct CIR objects and exact-size
 * cases. STRINGS_EXACT_C selects only the small ordinary-C exact-size input.
 * STRINGS_EXPECT_SHARED is added to the frontend RUNs ONLY after actual CIR
 * proves strings_literal_a and strings_literal_b name the same surviving
 * global. No extern "C": generated C++ has ordinary C++ linkage despite source
 * extern C.
 */
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

static const uint8_t expected_empty[1] = {0};
static const uint8_t expected_allnul[4] = {0, 0, 0, 0};
static const uint8_t expected_embedded[8] = {65, 0, 66, 0, 0, 0, 0, 0};
static const uint8_t expected_high[5] = {128, 255, 195, 169, 0};
static const uint8_t expected_escaped[5] = {34, 92, 10, 9, 0};
static const uint8_t expected_15[15] = {97,  98,  99,  100, 101, 102, 103, 104,
                                        105, 106, 107, 108, 109, 110, 0};
static const uint8_t expected_16[16] = {97,  98,  99,  100, 101, 102, 103, 104,
                                        105, 106, 107, 108, 109, 110, 111, 0};
static const uint8_t expected_17[17] = {97,  98,  99,  100, 101, 102,
                                        103, 104, 105, 106, 107, 108,
                                        109, 110, 111, 112, 0};
/* A hardcoded object of known extent: C's omitted entries are numeric zero. */
static const uint8_t expected_long[257] = {90};
static const uint8_t expected_external[5] = {7, 0, 128, 255, 9};
static const uint8_t expected_direct[4] = {65, 0, 66, 0};
static const uint8_t expected_identity[5] = {81, 0, 82, 0, 0};
static const uint8_t expected_exact[3] = {97, 98, 99};
static const uint8_t expected_exact_high[3] = {128, 255, 127};
static uint32_t calls_s8[15];
static uint32_t calls_u8[15];

static void require(int condition) {
  if (!condition)
    abort();
}

static const uint8_t *expected_bytes(int32_t id, uint64_t count) {
  const uint8_t *bytes = NULL;
  uint64_t extent = 0;
  switch (id) {
  case 1:
    bytes = expected_empty;
    extent = 1;
    break;
  case 2:
    bytes = expected_allnul;
    extent = 4;
    break;
  case 3:
    bytes = expected_embedded;
    extent = 8;
    break;
  case 4:
    bytes = expected_high;
    extent = 5;
    break;
  case 5:
    bytes = expected_escaped;
    extent = 5;
    break;
  case 6:
    bytes = expected_15;
    extent = 15;
    break;
  case 7:
    bytes = expected_16;
    extent = 16;
    break;
  case 8:
    bytes = expected_17;
    extent = 17;
    break;
  case 9:
    bytes = expected_long;
    extent = 257;
    break;
  case 10:
    bytes = expected_external;
    extent = 5;
    break;
  case 11:
    bytes = expected_direct;
    extent = 4;
    break;
  case 12:
    bytes = expected_identity;
    extent = 5;
    break;
  case 13:
    bytes = expected_exact;
    extent = 3;
    break;
  case 14:
    bytes = expected_exact_high;
    extent = 3;
    break;
  default:
    abort();
  }
  require(count == extent);
  return bytes;
}

/* These are the generated signatures: neither plain char* nor an extern-C ABI.
 */
void strings_probe_s8(int8_t *base, uint64_t count, int32_t id,
                      int32_t alignment) {
  const uint8_t *expected = expected_bytes(id, count);
  uint64_t index;
  require(alignment == 1 || alignment == 16);
  require((uintptr_t)base % (uint32_t)alignment == 0);
  ++calls_s8[id];
  for (index = 0; index < count; ++index) {
    int32_t scalar = expected[index] < 128 ? (int32_t)expected[index]
                                           : (int32_t)expected[index] - 256;
    require((uint8_t)base[index] == expected[index]);
    require((int32_t)base[index] == scalar);
    require((uintptr_t)&base[index] - (uintptr_t)&base[0] == index);
  }
}

void strings_probe_u8(uint8_t *base, uint64_t count, int32_t id,
                      int32_t alignment) {
  const uint8_t *expected = expected_bytes(id, count);
  uint64_t index;
  require(alignment == 1 || alignment == 16);
  require((uintptr_t)base % (uint32_t)alignment == 0);
  ++calls_u8[id];
  for (index = 0; index < count; ++index) {
    require(base[index] == expected[index]);
    require((int32_t)base[index] == (int32_t)expected[index]);
    require((uintptr_t)&base[index] - (uintptr_t)&base[0] == index);
  }
}

#if defined(STRINGS_HANDWRITTEN) || defined(STRINGS_EXACT_C)
extern int8_t strings_exact_global[3];
extern uint8_t strings_exact_unsigned[3];
int32_t strings_exact(void);
static void check_exact(void) {
  strings_probe_s8(strings_exact_global, 3, 13, 1);
  strings_probe_u8(strings_exact_unsigned, 3, 14, 1);
  require(sizeof(strings_exact_global) == 3);
  require(sizeof(strings_exact_unsigned) == 3);
  require(strings_exact() == 233);
  require(calls_s8[13] == 2 && calls_u8[14] == 2);
}
#endif

#ifndef STRINGS_EXACT_C
extern int32_t circc_string_0;
extern int8_t strings_global_s8[5];
extern uint8_t strings_global_u8[5];
extern int8_t strings_global_mut[8];
extern const int8_t strings_global_empty[1];
extern int8_t strings_global_allnul[4];
extern int8_t strings_global_16[16];
extern int8_t strings_global_17[17];
int8_t strings_external_s8[5] = {7, 0, -128, -1, 9};
uint8_t strings_external_u8[5] = {7, 0, 128, 255, 9};
int32_t strings_locals(int32_t delta);
int32_t strings_bounds(void);
int32_t strings_globals(int32_t delta);
int32_t strings_loop(int32_t rounds);
int8_t *strings_literal_a(void);
int8_t *strings_literal_b(void);
int8_t *strings_literal_other(void);
int32_t strings_literals(void);
int32_t strings_evaluated(void);

static void check_main_input(void) {
  int8_t *first;
  int8_t *second;
  int8_t *other;
  uint64_t index;
  static const uint8_t changed[8] = {65, 0, 66, 0, 0, 0, 0, 1};
  static const uint32_t expected_s8_calls[13] = {0, 4, 5, 11, 5, 4, 1,
                                                 2, 3, 1, 3,  1, 4};

  strings_probe_s8(strings_global_s8, 5, 4, 1);
  strings_probe_u8(strings_global_u8, 5, 4, 1);
  strings_probe_s8(strings_global_mut, 8, 3, 1);
  /* Read-only global inspected without a const-dropping harness cast. */
  require(strings_global_empty[0] == 0);
  strings_probe_s8(strings_global_allnul, 4, 2, 1);
  strings_probe_s8(strings_global_16, 16, 7, 16);
  strings_probe_s8(strings_global_17, 17, 8, 16);
  require(sizeof(strings_global_16) == 16);
  require(sizeof(strings_global_17) == 17);
  require(circc_string_0 == 37);

  require(strings_locals(3) == 120);
  require(strings_locals(-2) == 115);
  require(strings_locals(0) == 117);
  require(strings_bounds() == 147);
  require(strings_globals(3) == 167);
  require(strings_global_mut[7] == 3);
  require(strings_globals(-2) == 165);
  require(strings_globals(0) == 165);
  for (index = 0; index < 8; ++index)
    require((uint8_t)strings_global_mut[index] == changed[index]);
  require(strings_loop(0) == 0);
  require(strings_loop(1) == 131);
  require(strings_loop(3) == 393);
  require(strings_loop(3) == 393);

  first = strings_literal_a();
  second = strings_literal_b();
  other = strings_literal_other();
  strings_probe_s8(first, 5, 12, 1);
  strings_probe_s8(second, 5, 12, 1);
  strings_probe_s8(other, 5, 12, 1);
  require(first == strings_literal_a());
#if defined(STRINGS_HANDWRITTEN) || defined(STRINGS_EXPECT_SHARED)
  require(first == second);
#endif
#ifdef STRINGS_HANDWRITTEN
  /* Two deliberately distinct CIR globals with equal payload, never re-pooled.
   */
  require(first != other);
#endif
  require(strings_literals() == 1);
  require(strings_evaluated() == 199);
  for (index = 1; index < 13; ++index)
    require(calls_s8[index] == expected_s8_calls[index]);
  require(calls_u8[4] == 4 && calls_u8[10] == 3);
  require(circc_string_0 == 37);
}
#endif

int main(void) {
#ifndef STRINGS_EXACT_C
  check_main_input();
#endif
#if defined(STRINGS_HANDWRITTEN) || defined(STRINGS_EXACT_C)
  check_exact();
#endif
  return 0;
}
