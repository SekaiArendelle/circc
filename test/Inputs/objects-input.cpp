class Counter {
  int value_;
  int step_;

public:
  Counter(int value, int step);
  int get() const;
  void add(int n);
};
Counter::Counter(int value, int step) : value_(value), step_(step) {}
int Counter::get() const { return value_; }
void Counter::add(int n) { value_ += n * step_; }
struct Plain {
  int x;
  int y;
  int sum() const;
};
int Plain::sum() const { return x + y; }
int read_ptr(const Counter *p) { return p->get(); }
int read_ref(const Counter &r) { return r.get(); }
extern "C" int object23(int seed, int step) {
  Counter c(seed, step);
  c.add(seed);
  Plain p{seed, step};
  Plain q = p;
  return read_ptr(&c) + read_ref(c) + q.sum();
}
