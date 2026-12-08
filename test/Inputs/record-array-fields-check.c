/* Append after the generated translation so all calls use its exact types.
 * Native mirrors independently check layout and never cross translated APIs.
 */
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#if defined(__cplusplus) ||                                                    \
    (defined(__STDC_VERSION__) && __STDC_VERSION__ >= 202311L)
#define RAF_ALIGNOF(T) alignof(T)
#else
#define RAF_ALIGNOF(T) _Alignof(T)
#endif

static void raf_require(int condition) {
  if (!condition)
    abort();
}

/* No alignment query is taken on an expression (a GNU extension in C). */
#define RAF_LAYOUT(Type, Mirror, Element, Count, FieldOffset, AfterOffset,     \
                   Bytes, Alignment)                                           \
  do {                                                                         \
    Type object;                                                               \
    Element(*array)[Count] = &object.circc_field_1;                            \
    raf_require(sizeof(Type) == (Bytes));                                      \
    raf_require(RAF_ALIGNOF(Type) == (Alignment));                             \
    raf_require(offsetof(Type, circc_field_0) == 0);                           \
    raf_require(offsetof(Type, circc_field_1) == (FieldOffset));               \
    raf_require(offsetof(Type, circc_field_2) == (AfterOffset));               \
    raf_require(sizeof(*array) == (Count) * sizeof(Element));                  \
    raf_require(sizeof(Mirror) == (Bytes));                                    \
    raf_require(RAF_ALIGNOF(Mirror) == (Alignment));                           \
    raf_require(offsetof(Mirror, cells) == (FieldOffset));                     \
    raf_require(offsetof(Mirror, after) == (AfterOffset));                     \
  } while (0)

#if defined(RAF_HANDWRITTEN)
/* Definition uses the actual generated extern declaration and tag. */
struct circc_record_7374727563742e5241493332 ra_record_external;

struct ref_i8 {
  uint8_t before;
  int8_t cells[3];
  uint8_t after;
};
struct ref_u8 {
  uint8_t before;
  uint8_t cells[17];
  uint8_t after;
};
struct ref_i16 {
  uint8_t before;
  int16_t cells[3];
  uint16_t after;
};
struct ref_u16 {
  uint8_t before;
  uint16_t cells[1];
  uint16_t after;
};
struct ref_i32 {
  uint8_t before;
  int32_t cells[5];
  uint16_t after;
};
struct ref_u32 {
  uint8_t before;
  uint32_t cells[3];
  uint16_t after;
};
struct ref_i64 {
  uint8_t before;
  int64_t cells[3];
  uint16_t after;
};
struct ref_u64 {
  uint8_t before;
  uint64_t cells[3];
  uint16_t after;
};
struct ref_bool {
  uint8_t before;
  bool cells[3];
  uint8_t after;
};
struct ref_f32 {
  uint8_t before;
  float cells[3];
  uint16_t after;
};
struct ref_f64 {
  int8_t before;
  double cells[3];
  uint16_t after;
};

static void raf_layouts(void) {
  RAF_LAYOUT(struct circc_record_7374727563742e52414938, struct ref_i8, int8_t,
             3, 1, 4, 5, 1);
  RAF_LAYOUT(struct circc_record_7374727563742e52415538, struct ref_u8, uint8_t,
             17, 1, 18, 19, 1);
  RAF_LAYOUT(struct circc_record_7374727563742e5241493136, struct ref_i16,
             int16_t, 3, 2, 8, 10, 2);
  RAF_LAYOUT(struct circc_record_7374727563742e5241553136, struct ref_u16,
             uint16_t, 1, 2, 4, 6, 2);
  RAF_LAYOUT(struct circc_record_7374727563742e5241493332, struct ref_i32,
             int32_t, 5, 4, 24, 28, 4);
  RAF_LAYOUT(struct circc_record_7374727563742e5241553332, struct ref_u32,
             uint32_t, 3, 4, 16, 20, 4);
  RAF_LAYOUT(struct circc_record_7374727563742e5241493634, struct ref_i64,
             int64_t, 3, 8, 32, 40, 8);
  RAF_LAYOUT(struct circc_record_7374727563742e5241553634, struct ref_u64,
             uint64_t, 3, 8, 32, 40, 8);
  RAF_LAYOUT(struct circc_record_7374727563742e5241426f6f6c, struct ref_bool,
             bool, 3, 1, 4, 5, 1);
  RAF_LAYOUT(struct circc_record_7374727563742e5241463332, struct ref_f32,
             float, 3, 4, 16, 20, 4);
  RAF_LAYOUT(struct circc_record_7374727563742e5241463634, struct ref_f64,
             double, 3, 8, 32, 40, 8);
  {
    struct circc_record_7374727563742e4f6e654172726179 one;
    struct circc_record_7374727563742e41 two;
    int32_t (*one_array)[1] = &one.circc_field_0;
    int32_t (*two_array)[2] = &two.circc_field_0;
    raf_require(sizeof(one) == 4 && sizeof(*one_array) == 4);
    raf_require(sizeof(two) == 8 && sizeof(*two_array) == 8);
    raf_require(
        RAF_ALIGNOF(struct circc_record_7374727563742e4f6e654172726179) == 4);
    raf_require(RAF_ALIGNOF(struct circc_record_7374727563742e41) == 4);
    raf_require(offsetof(struct circc_record_7374727563742e4f6e654172726179,
                         circc_field_0) == 0);
    raf_require(offsetof(struct circc_record_7374727563742e41, circc_field_0) ==
                0);
  }
}

static void raf_family_i8(void) {
  struct circc_record_7374727563742e52414938 object;
  int8_t (*array)[3] = &object.circc_field_1;
  const int8_t expected[3] = {INT8_MIN, 7, INT8_MAX};
  size_t index;
  ra_write_i8(&object);
  raf_require(object.circc_field_0 == 81);
  raf_require(object.circc_field_2 == 211);
  for (index = 0; index < 3; ++index) {
    raf_require((*array)[index] == expected[index]);
    raf_require((uintptr_t)&(*array)[index] - (uintptr_t)&(*array)[0] ==
                index * sizeof(int8_t));
  }
  /* Every initialized element byte, not the unspecified record padding. */
  raf_require(memcmp(*array, expected, sizeof(expected)) == 0);
}

static void raf_family_u8(void) {
  struct circc_record_7374727563742e52415538 object;
  uint8_t (*array)[17] = &object.circc_field_1;
  const uint8_t expected[17] = {0,   1,   7,   17,  31,  63,  64,  95, 127,
                                128, 129, 159, 191, 223, 239, 254, 255};
  size_t index;
  ra_write_u8(&object);
  raf_require(object.circc_field_0 == 81);
  raf_require(object.circc_field_2 == 211);
  for (index = 0; index < 17; ++index) {
    raf_require((*array)[index] == expected[index]);
    raf_require((uintptr_t)&(*array)[index] - (uintptr_t)&(*array)[0] ==
                index * sizeof(uint8_t));
  }
  /* Every initialized element byte, not the unspecified record padding. */
  raf_require(memcmp(*array, expected, sizeof(expected)) == 0);
}

static void raf_family_i16(void) {
  struct circc_record_7374727563742e5241493136 object;
  int16_t (*array)[3] = &object.circc_field_1;
  const int16_t expected[3] = {INT16_MIN, -9, INT16_MAX};
  size_t index;
  ra_write_i16(&object);
  raf_require(object.circc_field_0 == 81);
  raf_require(object.circc_field_2 == 564);
  for (index = 0; index < 3; ++index) {
    raf_require((*array)[index] == expected[index]);
    raf_require((uintptr_t)&(*array)[index] - (uintptr_t)&(*array)[0] ==
                index * sizeof(int16_t));
  }
  /* Every initialized element byte, not the unspecified record padding. */
  raf_require(memcmp(*array, expected, sizeof(expected)) == 0);
}

static void raf_family_u16(void) {
  struct circc_record_7374727563742e5241553136 object;
  uint16_t (*array)[1] = &object.circc_field_1;
  const uint16_t expected[1] = {UINT16_MAX};
  size_t index;
  ra_write_u16(&object);
  raf_require(object.circc_field_0 == 81);
  raf_require(object.circc_field_2 == 564);
  for (index = 0; index < 1; ++index) {
    raf_require((*array)[index] == expected[index]);
    raf_require((uintptr_t)&(*array)[index] - (uintptr_t)&(*array)[0] ==
                index * sizeof(uint16_t));
  }
  /* Every initialized element byte, not the unspecified record padding. */
  raf_require(memcmp(*array, expected, sizeof(expected)) == 0);
}

static void raf_family_i32(void) {
  struct circc_record_7374727563742e5241493332 object;
  int32_t (*array)[5] = &object.circc_field_1;
  const int32_t expected[5] = {INT32_MIN, -37, 0, 91, INT32_MAX};
  size_t index;
  ra_write_i32(&object);
  raf_require(object.circc_field_0 == 81);
  raf_require(object.circc_field_2 == 564);
  for (index = 0; index < 5; ++index) {
    raf_require((*array)[index] == expected[index]);
    raf_require((uintptr_t)&(*array)[index] - (uintptr_t)&(*array)[0] ==
                index * sizeof(int32_t));
  }
  /* Every initialized element byte, not the unspecified record padding. */
  raf_require(memcmp(*array, expected, sizeof(expected)) == 0);
}

static void raf_family_u32(void) {
  struct circc_record_7374727563742e5241553332 object;
  uint32_t (*array)[3] = &object.circc_field_1;
  const uint32_t expected[3] = {0, UINT32_C(2147483648), UINT32_MAX};
  size_t index;
  ra_write_u32(&object);
  raf_require(object.circc_field_0 == 81);
  raf_require(object.circc_field_2 == 564);
  for (index = 0; index < 3; ++index) {
    raf_require((*array)[index] == expected[index]);
    raf_require((uintptr_t)&(*array)[index] - (uintptr_t)&(*array)[0] ==
                index * sizeof(uint32_t));
  }
  /* Every initialized element byte, not the unspecified record padding. */
  raf_require(memcmp(*array, expected, sizeof(expected)) == 0);
}

static void raf_family_i64(void) {
  struct circc_record_7374727563742e5241493634 object;
  int64_t (*array)[3] = &object.circc_field_1;
  const int64_t expected[3] = {INT64_MIN, INT64_C(17), INT64_MAX};
  size_t index;
  ra_write_i64(&object);
  raf_require(object.circc_field_0 == 81);
  raf_require(object.circc_field_2 == 564);
  for (index = 0; index < 3; ++index) {
    raf_require((*array)[index] == expected[index]);
    raf_require((uintptr_t)&(*array)[index] - (uintptr_t)&(*array)[0] ==
                index * sizeof(int64_t));
  }
  /* Every initialized element byte, not the unspecified record padding. */
  raf_require(memcmp(*array, expected, sizeof(expected)) == 0);
}

static void raf_family_u64(void) {
  struct circc_record_7374727563742e5241553634 object;
  uint64_t (*array)[3] = &object.circc_field_1;
  const uint64_t expected[3] = {0, UINT64_C(9223372036854775808), UINT64_MAX};
  size_t index;
  ra_write_u64(&object);
  raf_require(object.circc_field_0 == 81);
  raf_require(object.circc_field_2 == 564);
  for (index = 0; index < 3; ++index) {
    raf_require((*array)[index] == expected[index]);
    raf_require((uintptr_t)&(*array)[index] - (uintptr_t)&(*array)[0] ==
                index * sizeof(uint64_t));
  }
  /* Every initialized element byte, not the unspecified record padding. */
  raf_require(memcmp(*array, expected, sizeof(expected)) == 0);
}

static void raf_family_bool(void) {
  struct circc_record_7374727563742e5241426f6f6c object;
  bool (*array)[3] = &object.circc_field_1;
  const bool expected[3] = {true, false, true};
  size_t index;
  ra_write_bool(&object);
  raf_require(object.circc_field_0 == 81);
  raf_require(object.circc_field_2 == 211);
  for (index = 0; index < 3; ++index) {
    raf_require((*array)[index] == expected[index]);
    raf_require((uintptr_t)&(*array)[index] - (uintptr_t)&(*array)[0] ==
                index * sizeof(bool));
  }
  /* Every initialized element byte, not the unspecified record padding. */
  raf_require(memcmp(*array, expected, sizeof(expected)) == 0);
}

static void raf_family_f32(void) {
  struct circc_record_7374727563742e5241463332 object;
  float (*array)[3] = &object.circc_field_1;
  const float expected[3] = {-0.0f, 1.5f, -2.25f};
  size_t index;
  ra_write_f32(&object);
  raf_require(object.circc_field_0 == 81);
  raf_require(object.circc_field_2 == 564);
  for (index = 0; index < 3; ++index) {
    raf_require((*array)[index] == expected[index]);
    raf_require((uintptr_t)&(*array)[index] - (uintptr_t)&(*array)[0] ==
                index * sizeof(float));
  }
  /* Every initialized element byte, not the unspecified record padding. */
  raf_require(memcmp(*array, expected, sizeof(expected)) == 0);
  raf_require((*array)[0] == 0 && signbit((*array)[0]));
  raf_require(!signbit((*array)[1]) && signbit((*array)[2]));
}

static void raf_family_f64(void) {
  struct circc_record_7374727563742e5241463634 object;
  double (*array)[3] = &object.circc_field_1;
  const double expected[3] = {-0.0, 3.5, -9.25};
  size_t index;
  ra_write_f64(&object);
  raf_require(object.circc_field_0 == -73);
  raf_require(object.circc_field_2 == 13398);
  for (index = 0; index < 3; ++index) {
    raf_require((*array)[index] == expected[index]);
    raf_require((uintptr_t)&(*array)[index] - (uintptr_t)&(*array)[0] ==
                index * sizeof(double));
  }
  /* Every initialized element byte, not the unspecified record padding. */
  raf_require(memcmp(*array, expected, sizeof(expected)) == 0);
  raf_require((*array)[0] == 0 && signbit((*array)[0]));
  raf_require(!signbit((*array)[1]) && signbit((*array)[2]));
}

/* This helper compares defined values only. Padding is deliberately excluded.
 */
static void raf_values(struct circc_record_7374727563742e5241493332 *object,
                       const int32_t expected[5], uint8_t before,
                       uint16_t after) {
  size_t index;
  raf_require(object->circc_field_0 == before);
  raf_require(object->circc_field_2 == after);
  for (index = 0; index < 5; ++index) {
    raf_require(object->circc_field_1[index] == expected[index]);
    raf_require(ra_read_get(object, (int64_t)index) == expected[index]);
    raf_require(ra_read_decay(object, (int64_t)index) == expected[index]);
  }
  raf_require(memcmp(object->circc_field_1, expected, 5 * sizeof(int32_t)) ==
              0);
}

static void raf_values_and_copies(void) {
  struct circc_record_7374727563742e5241493332 original, copy, other, selected;
  const int32_t initial[5] = {INT32_MIN, -37, 0, 91, INT32_MAX};
  const int32_t get_mutated[5] = {101, -37, -202, 91, 303};
  const int32_t decay_mutated[5] = {-401, -37, 502, 91, -603};
  const int32_t other_values[5] = {701, -37, 0, 91, INT32_MAX};
  int32_t count;
  ra_local(&original);
  raf_values(&original, initial, 81, 564);
  ra_write_i32(&ra_record_external);
  raf_require(ra_global_element(0) == &ra_record_external.circc_field_1[0]);
  raf_require(ra_global_element(2) == &ra_record_external.circc_field_1[2]);
  raf_require(ra_global_element(4) == &ra_record_external.circc_field_1[4]);
  *ra_global_element(2) = 401;
  raf_require(ra_record_external.circc_field_1[0] == INT32_MIN);
  raf_require(ra_record_external.circc_field_1[2] == 401);
  raf_require(ra_record_external.circc_field_1[4] == INT32_MAX);
  raf_require(ra_record_external.circc_field_0 == 81 &&
              ra_record_external.circc_field_2 == 564);
  ra_set_get(&original, 0, 101);
  ra_set_get(&original, 2, -202);
  ra_set_get(&original, 4, 303);
  raf_values(&original, get_mutated, 81, 564);
  ra_set_decay(&original, 0, -401);
  ra_set_decay(&original, 2, 502);
  ra_set_decay(&original, 4, -603);
  raf_values(&original, decay_mutated, 81, 564);

  /* Actual generated record type crosses the native by-value interfaces. */
  copy = ra_identity(original);
  raf_values(&copy, decay_mutated, 81, 564);
  ra_roundtrip(&original, &copy);
  ra_set_get(&copy, 2, -202);
  copy.circc_field_1[0] = 101;
  copy.circc_field_1[4] = 303;
  copy.circc_field_0 = 91;
  copy.circc_field_2 = 654;
  raf_values(&copy, get_mutated, 91, 654);
  raf_values(&original, decay_mutated, 81, 564);
  raf_require(ra_neighbor(original) == 564);

  ra_copy(&original, &copy);
  raf_values(&copy, decay_mutated, 81, 564);
  ra_self(&copy);
  raf_values(&copy, decay_mutated, 81, 564);
  ra_set_get(&copy, 2, -202);
  copy.circc_field_0 = 91;
  raf_values(&original, decay_mutated, 81, 564);
  raf_require(copy.circc_field_1[2] == -202 && copy.circc_field_0 == 91);

  ra_write_i32(&other);
  ra_set_get(&other, 0, 701);
  selected = ra_choose(original, other, true);
  raf_values(&selected, decay_mutated, 81, 564);
  selected = ra_choose(original, other, false);
  raf_values(&selected, other_values, 81, 564);
  for (count = 0; count < 4; ++count) {
    selected = ra_swap_loop(original, other, count);
    raf_values(&selected, count % 2 ? other_values : decay_mutated, 81, 564);
  }
  raf_require(ra_pointer_merge(&original, &other, true) ==
              &original.circc_field_1[0]);
  raf_require(ra_pointer_merge(&original, &other, false) ==
              &other.circc_field_1[0]);
  raf_require(ra_unused_null() == 47);
  raf_require(ra_unused_base(NULL) == 47);
  raf_require(ra_unused_base(&original) == 47);
  raf_require(ra_read_decay(&original, 2) == 502); /* real valid-base access */
  {
    struct circc_record_7374727563742e5241493332 *loaded = &original;
    const int32_t loop_values[5] = {0, 1, 2, 3, 4};
    size_t index;
    for (index = 0; index < 5; ++index)
      raf_require(ra_loaded_element(&loaded, (int64_t)index) ==
                  &original.circc_field_1[index]);
    ra_field_loop(&original);
    raf_values(&original, loop_values, 81, 564);
    raf_values(&other, other_values, 81, 564);
  }
}

/* SEPARATE representation oracle: no record-value assignment or translated
 * field initialization occurs before comparison. Both native objects are live.
 * All bytes, including implicit inter-field/tail padding, get unsigned-char
 * writes before the only translated operation, whole-record cir.copy.
 * int32_t/u8/u16 have no trap representation in the admitted target profile.
 * The byte result is inspected before reading any typed destination field.
 */
static void raf_explicit_copy_bytes(void) {
  struct circc_record_7374727563742e5241493332 source, destination;
  unsigned char *src = (unsigned char *)&source;
  unsigned char *dst = (unsigned char *)&destination;
  unsigned char expected[28];
  size_t index;
  raf_require(sizeof(source) == 28);
  for (index = 0; index < sizeof(source); ++index) {
    expected[index] = (unsigned char)(19 + 7 * index);
    src[index] = expected[index];
    dst[index] = (unsigned char)(233 - 3 * index);
  }
  ra_copy(&source, &destination);
  for (index = 0; index < sizeof(source); ++index) {
    raf_require(dst[index] == expected[index]);
    raf_require(src[index] == expected[index]);
  }
  ra_self(&destination);
  for (index = 0; index < sizeof(source); ++index)
    raf_require(dst[index] == expected[index]);
  ra_copy(&source, &source);
  for (index = 0; index < sizeof(source); ++index)
    raf_require(src[index] == expected[index]);
}

struct ref_mixed {
  uint8_t before;
  int16_t cells[3];
  int32_t *pointer;
  float last[1];
  uint16_t after;
};
static void raf_mixed(void) {
  struct circc_record_7374727563742e52414d69786564 object;
  int16_t (*short_array)[3] = &object.circc_field_1;
  float (*float_array)[1] = &object.circc_field_3;
  const int16_t expected[3] = {-301, 507, -909};
  const float expected_float[1] = {-6.25f};
  int32_t pointed = -811;
  size_t index;
  raf_require(sizeof(object) == 24 &&
              RAF_ALIGNOF(struct circc_record_7374727563742e52414d69786564) ==
                  8);
  raf_require(offsetof(struct circc_record_7374727563742e52414d69786564,
                       circc_field_0) == 0);
  raf_require(offsetof(struct circc_record_7374727563742e52414d69786564,
                       circc_field_1) == 2);
  raf_require(offsetof(struct circc_record_7374727563742e52414d69786564,
                       circc_field_2) == 8);
  raf_require(offsetof(struct circc_record_7374727563742e52414d69786564,
                       circc_field_3) == 16);
  raf_require(offsetof(struct circc_record_7374727563742e52414d69786564,
                       circc_field_4) == 20);
  raf_require(sizeof(struct ref_mixed) == 24 &&
              RAF_ALIGNOF(struct ref_mixed) == 8);
  raf_require(offsetof(struct ref_mixed, cells) == 2 &&
              offsetof(struct ref_mixed, pointer) == 8);
  raf_require(offsetof(struct ref_mixed, last) == 16 &&
              offsetof(struct ref_mixed, after) == 20);
  raf_require(sizeof(*short_array) == 6 && sizeof(*float_array) == 4);
  ra_mixed(&object, &pointed);
  raf_require(object.circc_field_0 == 29 && object.circc_field_4 == 60001);
  raf_require(object.circc_field_2 == &pointed &&
              *object.circc_field_2 == -811);
  for (index = 0; index < 3; ++index) {
    raf_require((*short_array)[index] == expected[index]);
    raf_require((uintptr_t)&(*short_array)[index] -
                    (uintptr_t)&(*short_array)[0] ==
                2 * index);
  }
  raf_require(memcmp(*short_array, expected, sizeof(expected)) == 0);
  raf_require((*float_array)[0] == -6.25f);
  raf_require(memcmp(*float_array, expected_float, sizeof(expected_float)) ==
              0);
}

static unsigned raf_a2_observations;
void ra_a2_probe(int32_t *elements) {
  const int32_t expected[5] = {13, -8, 21, 34, -55};
  size_t index;
  ++raf_a2_observations;
  raf_require((uintptr_t)elements % 16 == 0);
  for (index = 0; index < 5; ++index) {
    raf_require(elements[index] == expected[index]);
    raf_require((uintptr_t)&elements[index] - (uintptr_t)&elements[0] ==
                4 * index);
  }
  raf_require(memcmp(elements, expected, sizeof(expected)) == 0);
}

static void raf_a2_strings_direct(void) {
  struct circc_array_storage_i32_5 wrapper;
  int32_t (*wrapped)[5] = &wrapper.circc_array_elements;
  int32_t (*direct)[3] = &ra_direct;
  int32_t *elements = ra_direct_elements();
  int8_t *a = ra_string_a();
  int8_t *same = ra_string_again();
  int8_t *b = ra_string_b();
  const unsigned char expected[3] = {65, 0, 66};
  size_t index;
  raf_require(RAF_ALIGNOF(struct circc_array_storage_i32_5) == 16);
  raf_require(sizeof(wrapper) == 32 && sizeof(*wrapped) == 20);
  raf_require(
      offsetof(struct circc_array_storage_i32_5, circc_array_elements) == 0);
  raf_require((uintptr_t)&(*wrapped)[4] - (uintptr_t)&(*wrapped)[0] == 16);
  raf_require(ra_a2_aligned() == 21);
  raf_require(raf_a2_observations == 1);
  raf_require(sizeof(*direct) == 12 && elements == &ra_direct[0]);
  raf_require(elements[0] == 0 && elements[1] == 0 && elements[2] == 0);
  elements[0] = 9;
  elements[1] = -5;
  elements[2] = 17;
  raf_require(ra_direct[0] == 9 && ra_direct[1] == -5 && ra_direct[2] == 17);
  raf_require(a == same && a != b);
  for (index = 0; index < 3; ++index) {
    raf_require((unsigned char)a[index] == expected[index]);
    raf_require((unsigned char)b[index] == expected[index]);
  }
}

int main(void) {
  raf_layouts();
  raf_family_i8();
  raf_family_u8();
  raf_family_i16();
  raf_family_u16();
  raf_family_i32();
  raf_family_u32();
  raf_family_i64();
  raf_family_u64();
  raf_family_bool();
  raf_family_f32();
  raf_family_f64();
  raf_values_and_copies();
  raf_explicit_copy_bytes();
  raf_mixed();
  raf_a2_strings_direct();
  return 0;
}

#elif defined(RAF_FRONTEND)
/* Owner uses int neighbors because a class with a short tail is marked padded
 * by this frontend. Plain still exercises implicit inter-field/tail padding. */
struct ref_owner {
  int32_t before;
  int32_t cells[5];
  int32_t after;
};
struct ref_plain {
  uint8_t before;
  int32_t cells[5];
  uint16_t after;
};
static unsigned raf_owner_observations[2];
static unsigned raf_plain_observations[4];
static int32_t raf_expected_seed;
static int32_t raf_expected_delta;

void raf_observe_owner(struct circc_record_636c6173732e4f776e6572 *object,
                       int32_t stage) {
  int32_t expected[5] = {raf_expected_seed - 9, raf_expected_seed - 3,
                         raf_expected_seed, raf_expected_seed + 5,
                         raf_expected_seed + 13};
  int32_t (*array)[5] = &object->circc_field_1;
  size_t index;
  raf_require(stage == 0 || stage == 1);
  ++raf_owner_observations[stage];
  if (stage == 1) {
    expected[0] += raf_expected_delta;
    expected[2] -= raf_expected_delta;
    expected[4] += 2 * raf_expected_delta;
  }
  raf_require(sizeof(*array) == 20);
  raf_require(object->circc_field_0 == 41 && object->circc_field_2 == 13398);
  for (index = 0; index < 5; ++index) {
    raf_require((*array)[index] == expected[index]);
    raf_require((uintptr_t)&(*array)[index] - (uintptr_t)&(*array)[0] ==
                4 * index);
  }
  raf_require(memcmp(*array, expected, sizeof(expected)) == 0);
}

void raf_observe_plain(struct circc_record_7374727563742e506c61696e *object,
                       int32_t stage) {
  int32_t expected[5] = {-19, 23, -31, 47, -59};
  int32_t (*array)[5] = &object->circc_field_1;
  size_t index;
  raf_require(stage >= 2 && stage <= 5);
  ++raf_plain_observations[stage - 2];
  if (stage == 5)
    expected[0] = raf_expected_seed + 99;
  raf_require(object->circc_field_0 == (stage == 5 ? 77 : 61));
  raf_require(object->circc_field_2 == 48879);
  raf_require(sizeof(*array) == 20);
  for (index = 0; index < 5; ++index)
    raf_require((*array)[index] == expected[index]);
  raf_require(memcmp(*array, expected, sizeof(expected)) == 0);
}

int main(void) {
  size_t index;
  RAF_LAYOUT(struct circc_record_636c6173732e4f776e6572, struct ref_owner,
             int32_t, 5, 4, 24, 28, 4);
  RAF_LAYOUT(struct circc_record_7374727563742e506c61696e, struct ref_plain,
             int32_t, 5, 4, 24, 28, 4);
  raf_require(raf_brace_probe(13) == 18);
  raf_require(raf_brace_probe(-5) == 0);
  raf_expected_seed = 13;
  raf_expected_delta = 4;
  raf_frontend_run(13, 4);
  raf_require(raf_seed_count == 1);
  raf_require(raf_read0 == 8 && raf_read2 == 9 && raf_read4 == 34);
  for (index = 0; index < 2; ++index)
    raf_require(raf_owner_observations[index] == 1);
  for (index = 0; index < 4; ++index)
    raf_require(raf_plain_observations[index] == 1);
  raf_expected_seed = -5;
  raf_expected_delta = -3;
  raf_frontend_run(-5, -3);
  raf_require(raf_seed_count == 1);
  raf_require(raf_read0 == -17 && raf_read2 == -2 && raf_read4 == 2);
  for (index = 0; index < 2; ++index)
    raf_require(raf_owner_observations[index] == 2);
  for (index = 0; index < 4; ++index)
    raf_require(raf_plain_observations[index] == 2);
  return 0;
}
#else
#error Append this harness to generated output and select RAF_HANDWRITTEN or RAF_FRONTEND
#endif
