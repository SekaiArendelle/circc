/* Shared independent oracle for translated handwritten/frontend output.
 * Compile this file in the same C/C++ mode as the translated source. Expected
 * answers below are hardcoded, not computed by a reference.
 * The handwritten address fixture uses implementation-defined pointer/integer
 * conversions and flat integral64 modulo address arithmetic. Invalid pointers
 * are only formed/observed; every dereference lands on a live array element.
 */
#include <assert.h>
#include <stdint.h>

int32_t arrays_local(int32_t seed);
int32_t arrays_globals(int32_t delta);
int32_t arrays_primitives(void);
int32_t arrays_control(int32_t selector);
int32_t arrays_addresses(int64_t signedIndex, uint64_t unsignedIndex);
int32_t arrays_bump(int32_t *element, int32_t delta);
extern int32_t arrays_zero[3];
extern const int32_t arrays_const[3];

/* Satisfies the external declaration in each translated input. */
int32_t arrays_external[3] = {10, 20, 30};
static int32_t bumpCalls;

int32_t arrays_bump(int32_t *element, int32_t delta) {
  int32_t before = *element;
  *element += delta;
  ++bumpCalls;
  return before;
}

int main(void) {
  assert(sizeof(void *) == 8);
  assert(sizeof(uintptr_t) == 8);
  assert(arrays_zero[0] == 0);
  assert(arrays_zero[1] == 0);
  assert(arrays_zero[2] == 0);
  assert(arrays_const[0] == 0);
  assert(arrays_const[1] == 0);
  assert(arrays_const[2] == 0);

  assert(arrays_local(3) == 20);
  assert(arrays_local(-2) == 0);
  assert(arrays_local(7) == 36);
  assert(bumpCalls == 3);

  assert(arrays_globals(3) == 38);
  assert(arrays_zero[1] == 3);
  assert(arrays_external[2] == 33);
  assert(arrays_globals(-2) == 36);
  assert(arrays_zero[1] == 1);
  assert(arrays_external[2] == 31);
  assert(arrays_globals(0) == 38);
  assert(arrays_zero[1] == 1);
  assert(arrays_external[2] == 31);
  assert(arrays_zero[0] == 0);
  assert(arrays_zero[2] == 0);
  assert(arrays_external[0] == 10);
  assert(arrays_external[1] == 20);
  assert(arrays_const[0] == 0);
  assert(arrays_const[1] == 0);
  assert(arrays_const[2] == 0);

  assert(arrays_primitives() == 14);
  assert(arrays_primitives() == 14);
  assert(arrays_control(0) == 15);
  assert(arrays_control(1) == 11);
  assert(arrays_control(2) == 11);
  assert(arrays_control(-7) == 19);
  assert(arrays_addresses(0, 2) == 49);
  assert(arrays_addresses(2, 0) == 49);
  assert(arrays_addresses(1, 1) == 51);
  return 0;
}
