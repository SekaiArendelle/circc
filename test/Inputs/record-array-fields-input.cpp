class Owner {
  int before_;
  int cells_[5];
  int after_;

public:
  Owner(int seed);
  void mutate(int delta);
  int read(int index) const;
};

Owner::Owner(int seed) {
  before_ = 41;
  cells_[0] = seed - 9;
  cells_[1] = seed - 3;
  cells_[2] = seed;
  cells_[3] = seed + 5;
  cells_[4] = seed + 13;
  after_ = 13398;
}
void Owner::mutate(int delta) {
  cells_[0] += delta;
  cells_[2] -= delta;
  cells_[4] += 2 * delta;
}
int Owner::read(int index) const { return cells_[index]; }

struct Plain {
  unsigned char before;
  int cells[5];
  unsigned short after;
};

int owner_read_ptr(const Owner *object, int index) {
  return object->read(index);
}
int owner_read_ref(const Owner &object, int index) {
  return object.read(index);
}

extern "C" {
void raf_observe_owner(Owner *object, int stage);
void raf_observe_plain(Plain *object, int stage);
int raf_seed_count = 0;
int raf_read0 = 0;
int raf_read2 = 0;
int raf_read4 = 0;
int raf_seed(int value) {
  ++raf_seed_count;
  return value;
}
void raf_frontend_run(int seed, int delta) {
  raf_seed_count = 0;
  Owner object(raf_seed(seed));
  raf_observe_owner(&object, 0);
  object.mutate(delta);
  raf_observe_owner(&object, 1);
  raf_read0 = owner_read_ptr(&object, 0);
  raf_read2 = owner_read_ref(object, 2);
  raf_read4 = object.read(4);
  Plain original;
  original.before = 61;
  original.cells[0] = -19;
  original.cells[1] = 23;
  original.cells[2] = -31;
  original.cells[3] = 47;
  original.cells[4] = -59;
  original.after = 48879;
  Plain copy = original;
  raf_observe_plain(&original, 2);
  raf_observe_plain(&copy, 3);
  copy.cells[0] = seed + 99;
  copy.before = 77;
  raf_observe_plain(&original, 4);
  raf_observe_plain(&copy, 5);
}
}

#include "record-array-fields-brace-probe.cpp"
