class BraceOwner {
  int cells_[3];

public:
  BraceOwner(int seed);
  int read(int index) const;
};
BraceOwner::BraceOwner(int seed) : cells_{seed, -2, 7} {}
int BraceOwner::read(int index) const { return cells_[index]; }
extern "C" int raf_brace_probe(int seed) {
  BraceOwner object(seed);
  return object.read(0) + object.read(1) + object.read(2);
}
