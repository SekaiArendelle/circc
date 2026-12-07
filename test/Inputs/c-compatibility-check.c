#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

int32_t scalar_add_i32(int32_t, int32_t);
uint16_t scalar_mul_u16(uint16_t, uint16_t);
int32_t scalar_shr_i32(int32_t, uint32_t);
int32_t scalar_cast_f64_i32(double);
bool scalar_bool_xor(bool, bool);
bool scalar_cast_p_b(int32_t *);
int32_t scalar_calls(void);
int32_t if_returns(bool, int32_t, int32_t);
int32_t ternary_effects(bool, int32_t);
bool short_circuit(bool, int32_t);
void while_loop(int32_t *);
int32_t pointer_alias_update(int32_t *, int32_t *, int32_t *, int32_t);
int32_t *pointer_retarget(int32_t **, int32_t *, int32_t);
int32_t pointer_block_swap(int32_t *, int32_t *);
int32_t folded_nested(bool);
bool folded_boolean(void);
uint64_t folded_unsigned(void);
float folded_float(void);
double folded_negative_zero(void);
int32_t *folded_null(void);
int32_t folded_blocks(void);
int32_t unfolded_local(void);

static int32_t ticks;
static int leftCalls;
static int rightCalls;
static int boolCalls;
static int observations;
static bool badObservation;

enum StateIndex {
  Cursor,
  Limit,
  Conditions,
  Bodies,
  BodyTrace,
  Steps,
  SkipTests,
  StopTests,
  Resets,
  StateSize
};

int32_t scalar_tick(void) { return ++ticks; }

bool loop_more(int32_t *state) {
  if (++state[Conditions] > 100)
    abort();
  return state[Cursor] < state[Limit];
}

void loop_tick(int32_t *state) {
  ++state[Cursor];
  ++state[Steps];
}

void loop_body(int32_t *state) {
  ++state[Bodies];
  state[BodyTrace] = state[BodyTrace] * 10 + state[Cursor];
}

void loop_reset(int32_t *state) {
  state[Cursor] = 0;
  ++state[Resets];
}

bool loop_skip(int32_t *state) {
  ++state[SkipTests];
  return state[Cursor] == 1;
}

bool loop_stop(int32_t *state) {
  ++state[StopTests];
  return state[Cursor] == 3;
}

int32_t effect_left(int32_t value) {
  ++leftCalls;
  return value + 11;
}

int32_t effect_right(int32_t value) {
  ++rightCalls;
  return value - 7;
}

bool effect_bool(int32_t value) {
  ++boolCalls;
  return value != 0;
}

void folded_observe(int32_t value) {
  ++observations;
  if (value != 45)
    badObservation = true;
}

int main(void) {
  // Check modular arithmetic and conversions under C's promotion rules at -O2.
  int32_t value = 12;
  if (scalar_add_i32(INT32_MAX, 1) != INT32_MIN ||
      scalar_mul_u16(UINT16_MAX, UINT16_MAX) != 1 ||
      scalar_shr_i32(-3, 1) != -2 || scalar_cast_f64_i32(-12.75) != -12 ||
      !scalar_bool_xor(true, false) || scalar_bool_xor(true, true) ||
      scalar_cast_p_b(NULL) || !scalar_cast_p_b(&value) ||
      scalar_calls() != 4 || ticks != 2)
    return 1;

  if (if_returns(true, 23, 29) != 23 || if_returns(false, 23, 29) != 29 ||
      ternary_effects(true, 31) != 42 || leftCalls != 1 || rightCalls != 0 ||
      ternary_effects(false, 31) != 24 || leftCalls != 1 || rightCalls != 1)
    return 2;
  if (short_circuit(false, 1) || boolCalls != 0 || short_circuit(true, 0) ||
      boolCalls != 1 || !short_circuit(true, 1) || boolCalls != 2)
    return 3;

  int32_t state[StateSize] = {0, 4};
  const int32_t expected[StateSize] = {4, 4, 5, 4, 123, 4, 0, 0, 0};
  while_loop(state);
  for (int index = 0; index < StateSize; ++index)
    if (state[index] != expected[index])
      return 4;

  int32_t other = 78;
  int32_t saved = 0;
  if (pointer_alias_update(&value, &value, &saved, 56) != 56 || value != 56 ||
      saved != 12)
    return 5;
  int32_t *slot = &value;
  if (pointer_retarget(&slot, &other, 90) != &value || slot != &other ||
      value != 90 || other != 78 ||
      pointer_retarget(&slot, NULL, -34) != &other || slot != NULL ||
      other != -34)
    return 6;
  value = 12;
  other = 34;
  if (pointer_block_swap(&value, &other) != 34 || value != 34 || other != 34)
    return 7;

  if (folded_nested(true) != 45 || observations != 2 || badObservation ||
      folded_nested(false) != 45 || observations != 4 || badObservation ||
      !folded_boolean() || folded_unsigned() != UINT64_C(4294967296) ||
      folded_float() != 2.5f || folded_null() != NULL ||
      folded_blocks() != -9 || unfolded_local() != 45)
    return 8;
  double negativeZero = folded_negative_zero();
  if (negativeZero != 0.0 || !signbit(negativeZero))
    return 9;
  return 0;
}
