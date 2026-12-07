#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

extern bool c_enabled;
extern int32_t *c_empty;
int32_t class(int32_t);
bool and(bool);
bool c_false(void);
int32_t *c_null(void);
int32_t c_update(int32_t *, int32_t);
int32_t c_choose(bool, int32_t, int32_t);
int32_t c_call(int32_t);

int main(void) {
  if (!c_enabled || c_empty != NULL || c_null() != NULL || c_false())
    return 1;
  if (class(-42) != -42 || c_call(73) != 73 || and(true) || !and(false))
    return 2;
  int32_t value = 12;
  if (c_update(&value, -34) != 12 || value != -34)
    return 3;
  if (c_choose(true, 23, 29) != 23 || c_choose(false, 23, 29) != 29)
    return 4;
  return 0;
}
