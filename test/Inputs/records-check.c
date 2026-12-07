#include <assert.h>
#include <stdbool.h>
#include <stdint.h>

int32_t record_copy(int32_t a, int32_t b);
int32_t record_value(int32_t a, int32_t b);
bool record_layout(int8_t mark, int32_t number, double scale);
int32_t record_unused_member(void);
int32_t record_self_copy(int32_t a);
int32_t record_choose(int32_t a, int32_t b, bool condition);
int32_t record_swap(int32_t a, int32_t b, int32_t count);

int main(void) {
  for (int32_t a = -20; a <= 20; ++a) {
    for (int32_t b = -10; b <= 10; ++b) {
      assert(record_copy(a, b) == a + b);
      assert(record_value(a, b) == a + b);
      assert(record_choose(a, b, true) == a);
      assert(record_choose(a, b, false) == b);
      for (int32_t count = 0; count != 8; ++count)
        assert(record_swap(a, b, count) == (count % 2 == 0 ? a : b));
      assert(record_layout((int8_t)a, b, (double)a * 0.5));
    }
    assert(record_self_copy(a) == a);
  }
  assert(record_layout(INT8_MIN, INT32_MIN, -0.0));
  assert(record_layout(INT8_MAX, INT32_MAX, 1.0e200));
  assert(record_unused_member() == 42);
  return 0;
}
