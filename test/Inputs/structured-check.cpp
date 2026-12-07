#include <stdint.h>
#include <stdlib.h>

int32_t scoped_value(int32_t);
int32_t if_early(bool, int32_t, int32_t);
int32_t if_returns(bool, int32_t, int32_t);
void while_loop(int32_t *);
void do_loop(int32_t *);
void do_exits(int32_t *);
void for_loop(int32_t *);
void nested_loops(int32_t *, int32_t *);
int32_t ternary_effects(bool, int32_t);
bool short_circuit(bool, int32_t);
int32_t flat_order(int32_t);

namespace {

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

int leftCalls = 0;
int rightCalls = 0;
int boolCalls = 0;

bool sameState(const int32_t *actual, const int32_t *expected) {
  for (int index = 0; index < StateSize; ++index)
    if (actual[index] != expected[index])
      return false;
  return true;
}

} // namespace

// Counting each region independently catches incorrect entry, backedge, and
// continue targets. Bound condition evaluations so a broken loop fails quickly.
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

int main() {
  if (scoped_value(42) != 42 || scoped_value(-9) != -9 ||
      flat_order(-42) != -42)
    return 1;

  if (if_early(true, 23, 29) != 23 || leftCalls != 0 || rightCalls != 0)
    return 2;
  if (if_early(false, 23, 29) != 22 || leftCalls != 0 || rightCalls != 1)
    return 3;
  if (if_returns(true, 23, 29) != 23 || if_returns(false, 23, 29) != 29)
    return 13;

  const int32_t limits[] = {0, 1, 4};
  for (int32_t limit : limits) {
    int32_t trace = 0;
    for (int32_t cursor = 0; cursor < limit; ++cursor)
      trace = trace * 10 + cursor;
    int32_t expected[StateSize] = {limit, limit, limit + 1, limit, trace,
                                   limit, 0,     0,         0};
    int32_t whileState[StateSize] = {0, limit};
    while_loop(whileState);
    if (!sameState(whileState, expected))
      return 4;
    int32_t forState[StateSize] = {0, limit};
    for_loop(forState);
    if (!sameState(forState, expected))
      return 5;

    int32_t iterations = limit == 0 ? 1 : limit;
    int32_t doExpected[StateSize] = {
        iterations, limit, iterations, iterations, trace, iterations, 0, 0, 0};
    int32_t doState[StateSize] = {0, limit};
    do_loop(doState);
    if (!sameState(doState, doExpected))
      return 6;
  }

  int32_t doExitState[StateSize] = {0, 5};
  const int32_t doExitExpected[StateSize] = {3, 5, 2, 1, 2, 3, 3, 2, 0};
  do_exits(doExitState);
  if (!sameState(doExitState, doExitExpected))
    return 14;

  int32_t outer[StateSize] = {0, 5};
  int32_t inner[StateSize] = {0, 5};
  nested_loops(outer, inner);
  const int32_t outerExpected[StateSize] = {3, 5, 4, 2, 2, 3, 4, 3, 0};
  const int32_t innerExpected[StateSize] = {3, 5, 12, 4, 2222, 12, 12, 8, 4};
  if (!sameState(outer, outerExpected) || !sameState(inner, innerExpected))
    return 7;

  leftCalls = rightCalls = 0;
  if (ternary_effects(true, 31) != 42 || leftCalls != 1 || rightCalls != 0)
    return 8;
  if (ternary_effects(false, 31) != 24 || leftCalls != 1 || rightCalls != 1)
    return 9;
  if (short_circuit(false, 1) || boolCalls != 0)
    return 10;
  if (short_circuit(true, 0) || boolCalls != 1)
    return 11;
  if (!short_circuit(true, 1) || boolCalls != 2)
    return 12;
  return 0;
}
