#include <assert.h>
#include <stdint.h>

extern int64_t literal_signed_min_global;
extern uint64_t literal_unsigned_high_global;
extern uint64_t literal_unsigned_max_global;
extern int64_t literal_signed_near_min_global;
extern uint64_t literal_unsigned_below_high_global;

int64_t literal_signed_min(void);
uint64_t literal_unsigned_high(void);
uint64_t literal_unsigned_max(void);
int64_t literal_signed_near_min(void);
uint64_t literal_unsigned_below_high(void);

static void check_literal_results(void) {
  assert(literal_signed_min() == INT64_MIN);
  assert(literal_unsigned_high() == UINT64_C(9223372036854775808));
  assert(literal_unsigned_max() == UINT64_MAX);
  assert(literal_signed_near_min() == -INT64_MAX);
  assert(literal_unsigned_below_high() == UINT64_C(9223372036854775807));
}

int main(void) {
  check_literal_results();
  assert(literal_signed_min_global == INT64_MIN);
  assert(literal_unsigned_high_global == UINT64_C(9223372036854775808));
  assert(literal_unsigned_max_global == UINT64_MAX);
  assert(literal_signed_near_min_global == -INT64_MAX);
  assert(literal_unsigned_below_high_global == UINT64_C(9223372036854775807));

  literal_signed_min_global += INT64_C(1);
  literal_unsigned_high_global -= UINT64_C(1);
  literal_unsigned_max_global += UINT64_C(1);
  literal_signed_near_min_global -= INT64_C(1);
  literal_unsigned_below_high_global += UINT64_C(1);
  assert(literal_signed_min_global == -INT64_MAX);
  assert(literal_unsigned_high_global == UINT64_C(9223372036854775807));
  assert(literal_unsigned_max_global == UINT64_C(0));
  assert(literal_signed_near_min_global == INT64_MIN);
  assert(literal_unsigned_below_high_global == UINT64_C(9223372036854775808));
  check_literal_results();
  return 0;
}
