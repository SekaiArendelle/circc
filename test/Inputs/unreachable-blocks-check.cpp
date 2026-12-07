#include <stdint.h>

int32_t dead_cycle(int32_t);
int32_t dead_forward(int32_t);
int32_t dead_self_loop(int32_t);
int32_t reachable_reverse_layout(int32_t);

static int identityCalls;
int32_t identity(int32_t value) {
  ++identityCalls;
  return value;
}

int main() {
  return dead_cycle(11) == 11 && dead_cycle(-11) == -11 &&
                 dead_forward(22) == 22 && dead_forward(-22) == -22 &&
                 dead_self_loop(33) == 33 && dead_self_loop(-33) == -33 &&
                 reachable_reverse_layout(42) == 42 &&
                 reachable_reverse_layout(-42) == -42 && identityCalls == 4
             ? 0
             : 1;
}
