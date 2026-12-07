#include <assert.h>
#include <stdint.h>

int32_t switch_no_default(int32_t selector);
int32_t switch_default_first(int32_t selector);
int32_t switch_default_middle(int32_t selector, int32_t stop);
int32_t switch_once(int32_t *count, int32_t selector);
int32_t switch_empty_default(int32_t *count, int32_t selector);
int32_t switch_u32(uint32_t selector);
int32_t switch_i64(int64_t selector);
int32_t switch_u64(uint64_t selector);
int32_t switch_nesting(int32_t outer, int32_t inner);
int32_t switch_for(int32_t mode, int32_t limit);
int32_t switch_while(int32_t mode, int32_t limit);
int32_t switch_do(int32_t mode, int32_t limit);
#ifndef SWITCH_FRONTEND
int32_t switch_flat_edges(int32_t selector, int32_t a, int32_t b,
                          int32_t count);
#endif

/* These effects live outside translated code, so dispatch cannot duplicate or
 * erase them without the independent counters/results observing it.
 */
int32_t switch_select_once(int32_t *count, int32_t selector) {
  ++*count;
  return selector;
}

void switch_accumulate(int32_t *result, int32_t delta) { *result += delta; }

static void check_dispatch(void) {
  assert(switch_no_default(-3) == 13);
  assert(switch_no_default(1) == 20);
  assert(switch_no_default(2) == 20);
  assert(switch_no_default(4) == 14);
  assert(switch_no_default(0) == 10);
  assert(switch_no_default(99) == 10);

  assert(switch_default_first(1) == 7);
  assert(switch_default_first(2) == 22);
  assert(switch_default_first(-1) == 10);
  assert(switch_default_first(99) == 10);

  assert(switch_default_middle(0, 0) == 15);
  assert(switch_default_middle(0, 1) == 3);
  assert(switch_default_middle(0, -1) == 3);
  assert(switch_default_middle(-1, 0) == 13);
  assert(switch_default_middle(-1, 1) == 13);
  assert(switch_default_middle(2, 0) == 9);
  assert(switch_default_middle(3, 0) == 33);
}

static void check_selector_effects(void) {
  int32_t count = 10;
  assert(switch_once(&count, -1) == 31);
  assert(count == 11);
  assert(switch_once(&count, 5) == 35);
  assert(count == 12);
  assert(switch_once(&count, 99) == 39);
  assert(count == 13);
  assert(switch_empty_default(&count, -1) == 10);
  assert(count == 15);
  assert(switch_empty_default(&count, 5) == 10);
  assert(count == 17);
  assert(switch_empty_default(&count, 99) == 10);
  assert(count == 19);
}

static void check_case_widths(void) {
  assert(switch_u32(UINT32_C(0)) == 40);
  assert(switch_u32(UINT32_C(2147483648)) == 41);
  assert(switch_u32(UINT32_MAX) == 42);
  assert(switch_u32(UINT32_C(2147483647)) == 43);
  assert(switch_u32(UINT32_C(2147483649)) == 43);
  assert(switch_i64(INT64_MIN) == 51);
  assert(switch_i64(-INT64_C(1)) == 52);
  assert(switch_i64(INT64_MIN + INT64_C(1)) == 53);
  assert(switch_i64(INT64_C(0)) == 53);
  assert(switch_i64(INT64_MAX) == 53);
  assert(switch_u64(UINT64_C(9223372036854775808)) == 61);
  assert(switch_u64(UINT64_MAX) == 62);
  assert(switch_u64(UINT64_C(9223372036854775807)) == 63);
  assert(switch_u64(UINT64_C(9223372036854775809)) == 63);
  assert(switch_u64(UINT64_MAX - UINT64_C(1)) == 63);
  assert(switch_u64(UINT64_C(0)) == 63);
}

static void check_exit_ownership(void) {
  static const int32_t limits[] = {0, 1, 2, 3, 5, 6};
  static const int32_t skipped[] = {0, 91, 92, 93, 335, 1056};
  static const int32_t ordinary[] = {0, 91, 192, 193, 435, 1156};
  unsigned int index;
  assert(switch_nesting(0, 1) == 155);
  assert(switch_nesting(0, 9) == 157);
  assert(switch_nesting(1, 1) == 161);
  assert(switch_nesting(9, 1) == 193);
  for (index = 0; index < sizeof(limits) / sizeof(limits[0]); ++index) {
    assert(switch_for(7, limits[index]) == skipped[index]);
    assert(switch_for(9, limits[index]) == ordinary[index]);
    assert(switch_while(7, limits[index]) == skipped[index]);
    assert(switch_while(9, limits[index]) == ordinary[index]);
    assert(switch_do(7, limits[index]) ==
           (limits[index] == 0 ? 91 : skipped[index]));
    assert(switch_do(9, limits[index]) ==
           (limits[index] == 0 ? 91 : ordinary[index]));
  }
}

#ifndef SWITCH_FRONTEND
static void check_flat_edges(void) {
  static const int32_t case_results[] = {2728, 7273, 2728, 7273, 2728};
  static const int32_t default_results[] = {2728, 7273, 7273, 2728, 2728};
  int32_t count;
  /* Encoding includes both scalar arguments and different record fields:
   * 1000 * left + 100 * right + 10 * left_record[0] + right_record[1].
   * Case 0 subtracts 1; default subtracts 2; both edges swap both pairs.
   */
  for (count = 0; count <= 4; ++count) {
    assert(switch_flat_edges(0, 2, 7, count) == case_results[count]);
    assert(switch_flat_edges(9, 2, 7, count) == default_results[count]);
    assert(switch_flat_edges(-1, 2, 7, count) == default_results[count]);
  }
  assert(switch_flat_edges(0, -3, 8, 0) == -2221);
  assert(switch_flat_edges(0, -3, 8, 1) == 7778);
  assert(switch_flat_edges(9, -3, 8, 2) == 7778);
  assert(switch_flat_edges(0, 2, 7, -1) == 2728);
}
#endif

int main(void) {
  check_dispatch();
  check_selector_effects();
  check_case_widths();
  check_exit_ownership();
#ifndef SWITCH_FRONTEND
  check_flat_edges();
#endif
  return 0;
}
