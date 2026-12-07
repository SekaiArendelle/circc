// Header-free C++23 source for the primitive array storage round trip.
// Every array is smaller than 16 bytes; no enhanced align16 is requested here.
// Locals have no aggregate initializer: each read follows an element store.
// All pointer arithmetic in this source stays in [begin, one-past] of a live
// array. The harness passes signedIndex/unsignedIndex in [0, 2].
extern "C" {
int arrays_bump(int *element, int delta);
int arrays_zero[3];
extern int arrays_external[3];
static int arrays_internal[3];
extern const int arrays_const[3] = {};
}

extern "C" int arrays_local(int seed) {
  int cells[3];
  cells[0] = seed;
  cells[1] = seed + 2;
  cells[2] = seed - 1;
  int before = arrays_bump(&cells[1], 5);
  return cells[0] + cells[1] + cells[2] + before;
}

extern "C" int arrays_globals(int delta) {
  const int *readOnly = arrays_const;
  arrays_zero[1] += delta;
  arrays_internal[1] += 2;
  arrays_external[2] += delta;
  return arrays_zero[0] + arrays_zero[1] + arrays_zero[2] + arrays_internal[0] +
         arrays_internal[1] + arrays_internal[2] + arrays_external[2] +
         readOnly[0];
}

extern "C" int arrays_primitives() {
  signed char signed8[2];
  unsigned char unsigned8[1];
  short signed16[1];
  unsigned short unsigned16[1];
  int signed32[1];
  unsigned int unsigned32[1];
  long long signed64[1];
  unsigned long long unsigned64[1];
  bool booleans[2];
  float single[1];
  double real[1];
  signed8[0] = -3;
  signed8[1] = 4;
  unsigned8[0] = 5;
  signed16[0] = -6;
  unsigned16[0] = 7;
  signed32[0] = -8;
  unsigned32[0] = 9;
  signed64[0] = -10;
  unsigned64[0] = 11;
  booleans[0] = false;
  booleans[1] = true;
  single[0] = 1.5f;
  real[0] = 2.5;
  return int(signed8[0]) + int(signed8[1]) + int(unsigned8[0]) +
         int(signed16[0]) + int(unsigned16[0]) + signed32[0] +
         int(unsigned32[0]) + int(signed64[0]) + int(unsigned64[0]) +
         int(booleans[0]) + int(booleans[1]) + int(single[0] + real[0]);
}

extern "C" int arrays_control(int selector) {
  int cells[3];
  for (int index = 0; index < 3; ++index)
    cells[index] = (index + 1) * 2;
  switch (selector) {
  case 0:
    cells[1] += 3;
    break;
  case 1:
  case 2:
    cells[2] -= 1;
    break;
  default:
    cells[0] += 7;
    break;
  }
  return cells[0] + cells[1] + cells[2];
}

extern "C" int arrays_addresses(long long signedIndex,
                                unsigned long long unsignedIndex) {
  int cells[3];
  cells[0] = 7;
  cells[1] = 11;
  cells[2] = 13;
  int *onePast = cells + 3;
  int *last = onePast - 1;
  int *liveAgain = (cells + 3) - 1;
  // Defined native pointer differences provide the same three-point success
  // score. Handwritten CIR additionally observes the flat64 bad-range offsets.
  int score = int(onePast - cells == 3) + int(last - cells == 2) +
              int(liveAgain - cells == 2);
  return cells[signedIndex] + cells[unsignedIndex] + *last + *liveAgain + score;
}
