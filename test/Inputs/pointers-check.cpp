#include <stdint.h>

#ifdef POINTERS_BLOCKS
int32_t pointer_top_load_store(int32_t *, int32_t);
int32_t pointer_block_update(int32_t *, int32_t);
int32_t *pointer_block_retarget(int32_t **, int32_t *, int32_t);
int32_t pointer_block_swap(int32_t *, int32_t *);
#else
int32_t pointer_load(int32_t *);
int32_t pointer_store(int32_t *, int32_t);
int32_t pointer_alias_update(int32_t *, int32_t *, int32_t *, int32_t);
int32_t *pointer_retarget(int32_t **, int32_t *, int32_t);
#endif

int main() {
  int32_t value = 12;
  int32_t other = 78;
  int32_t *slot = &value;
#ifdef POINTERS_BLOCKS
  if (pointer_top_load_store(&value, 34) != 34 || value != 34)
    return 1;
  if (pointer_block_update(&value, 56) != 34 || value != 56)
    return 2;

  // A loaded pointer must retain its old target after the slot is overwritten.
  if (pointer_block_retarget(&slot, &other, 90) != &value || slot != &other ||
      value != 90 || other != 78)
    return 3;
  if (pointer_block_retarget(&slot, nullptr, -34) != &other ||
      slot != nullptr || other != -34 || value != 90)
    return 4;

  // The backedge swaps pointers before copying through the exit arguments.
  value = 12;
  other = 34;
  if (pointer_block_swap(&value, &other) != 34 || value != 34 || other != 34)
    return 5;
  value = -56;
  other = 78;
  if (pointer_block_swap(&other, &value) != -56 || value != -56 || other != -56)
    return 6;
  if (pointer_block_swap(&value, &value) != -56 || value != -56)
    return 7;
#else
  if (pointer_load(&value) != 12 || value != 12)
    return 1;
  if (pointer_store(&value, 34) != 34 || value != 34)
    return 2;

  // Check both aliasing and distinct addresses, including the pre-store load.
  int32_t saved = 0;
  if (pointer_alias_update(&value, &value, &saved, 56) != 56 || value != 56 ||
      saved != 34)
    return 3;
  if (pointer_alias_update(&value, &other, &saved, 90) != 56 || value != 56 ||
      other != 90 || saved != 56)
    return 4;

  if (pointer_retarget(&slot, &other, 12) != &value || slot != &other ||
      value != 12 || other != 90)
    return 5;
  if (pointer_retarget(&slot, nullptr, -34) != &other || slot != nullptr ||
      other != -34 || value != 12)
    return 6;
#endif
  return 0;
}
