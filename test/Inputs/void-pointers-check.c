/* Shared oracle for handwritten and frontend translations under the flat64
 * address contract. Compile in the generated source's C/C++ mode; expected
 * results are independent of the translator. Typed accesses use live compatible
 * naturally aligned objects, while misaligned casts only transport addresses.
 */
#include <assert.h>
#include <stddef.h>
#include <stdint.h>

void *void_identity(void *value);
int32_t void_update(void *data, int32_t delta);
void *void_exchange(void **slot, void *value);
void *void_choose(int32_t flag, void *a, void *b);
void *void_state_exchange(void *value);
int32_t void_predicates(void *a, void *b);
int32_t void_record(void *data, int32_t tag);
void *void_misaligned(void *data);
void *void_opaque_scope(int32_t flag, void *data);
int32_t *void_null_cast(void);
extern void *void_state;

int main(void) {
  int32_t left = 17;
  int32_t right = -9;
  int32_t record_value = 31;
  int32_t record_other = -6;
  void *a = &left;
  void *b = &right;
  void *slot = NULL;
  double storage[2] = {1.25, -2.5};
  unsigned char *bytes = (unsigned char *)storage;
  void *misaligned = bytes + 1;

  assert(sizeof(void *) == 8);
  assert(void_identity(NULL) == NULL);
  assert(void_identity(a) == a);
  assert(void_identity(b) == b);

  assert(void_update(a, 5) == 22);
  assert(left == 22);
  assert(void_update(b, -4) == -13);
  assert(right == -13);
  assert(void_update(a, -10) == 12);
  assert(left == 12);

  /* &slot designates a real void* object. There is no void** arithmetic. */
  assert(void_exchange(&slot, a) == NULL);
  assert(slot == a);
  assert(void_exchange(&slot, b) == a);
  assert(slot == b);
  assert(void_exchange(&slot, NULL) == b);
  assert(slot == NULL);

  assert(void_choose(1, a, b) == a);
  assert(void_choose(0, a, b) == b);
  assert(void_choose(-3, a, b) == a);
  assert(void_choose(1, NULL, b) == NULL);
  assert(void_choose(0, a, NULL) == NULL);

  assert(void_state == NULL);
  assert(void_state_exchange(a) == NULL);
  assert(void_state == a);
  assert(void_state_exchange(b) == a);
  assert(void_state == b);
  assert(void_state_exchange(NULL) == b);
  assert(void_state == NULL);
  void_state = a;
  assert(void_state_exchange(NULL) == a);
  assert(void_state == NULL);

  /* Encodes eq + 2*ne + 4*truth(a) + 8*truth(b). */
  assert(void_predicates(NULL, NULL) == 1);
  assert(void_predicates(a, a) == 13);
  assert(void_predicates(a, b) == 14);
  assert(void_predicates(a, NULL) == 6);
  assert(void_predicates(NULL, b) == 10);

  assert(void_record(&record_value, 7) == 38);
  assert(void_record(&record_value, -40) == -9);
  assert(void_record(&record_other, 2) == -4);
  assert(record_value == 31);
  assert(record_other == -6);

  /* The byte offset stays inside a live double's object representation. The
   * translated casts transport its address; neither typed result is
   * dereferenced. uintptr_t is used here to check alignment, never to
   * synthesize a pointer.
   */
#ifdef __cplusplus
  assert((uintptr_t)misaligned % alignof(double) != 0);
#else
  assert((uintptr_t)misaligned % _Alignof(double) != 0);
#endif
  assert(void_misaligned(misaligned) == misaligned);
  assert(void_misaligned(storage) == (void *)storage);
  assert(void_misaligned(NULL) == NULL);
  assert(storage[0] == 1.25);
  assert(storage[1] == -2.5);

  assert(void_opaque_scope(1, a) == a);
  assert(void_opaque_scope(0, a) == NULL);
  assert(void_opaque_scope(-2, b) == b);
  assert(void_opaque_scope(1, NULL) == NULL);
  assert(void_null_cast() == NULL);
  return 0;
}
