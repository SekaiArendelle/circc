// Header-free C++23 input mirroring the handwritten exports and mutable global.
// Typed dereferences require live compatible naturally aligned ints; misaligned
// and incomplete-record pointers are transported without dereferencing them.
struct VoidRecord {
  void *data;
  int tag;
};

struct VoidOpaque;

extern "C" {
void *void_state = nullptr;
}

extern "C" void *void_identity(void *value) {
  void *saved = value;
  return static_cast<void *>(saved);
}

extern "C" int void_update(void *data, int delta) {
  int *typed = static_cast<int *>(data);
  int *same_type = static_cast<int *>(typed);
  void *erased = same_type;
  int *target = static_cast<int *>(void_identity(erased));
  *target += delta;
  return *target;
}

extern "C" void *void_exchange(void **slot, void *value) {
  void *previous = *slot;
  *slot = void_identity(value);
  return previous;
}

extern "C" void *void_choose(int flag, void *a, void *b) {
  void *selected;
  {
    selected = flag ? void_identity(a) : void_identity(b);
  }
  return selected;
}

extern "C" void *void_state_exchange(void *value) {
  return void_exchange(&void_state, value);
}

extern "C" int void_predicates(void *a, void *b) {
  return (a == b) + 2 * (a != b) + 4 * static_cast<bool>(a) +
         8 * static_cast<bool>(b);
}

extern "C" int void_record(void *data, int tag) {
  VoidRecord record;
  record.data = data;
  record.tag = tag;
  return *static_cast<int *>(record.data) + record.tag;
}

extern "C" void *void_misaligned(void *data) {
  // No dereference, even when data is misaligned. The discarded cast can be
  // erased by the frontend; void-pointers.cir deliberately keeps that
  // operation.
  (void)static_cast<int *>(data);
  double *typed = static_cast<double *>(data);
  return static_cast<void *>(typed);
}

extern "C" void *void_opaque_scope(int flag, void *data) {
  VoidOpaque *selected;
  {
    VoidOpaque *typed = static_cast<VoidOpaque *>(data);
    selected = flag ? typed : nullptr;
  }
  return static_cast<void *>(selected);
}

extern "C" int *void_null_cast() {
  void *const null_value = nullptr;
  return static_cast<int *>(null_value);
}
