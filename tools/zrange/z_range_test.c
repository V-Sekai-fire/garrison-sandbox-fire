/* Runtime check of the Lean-emitted Z-order range kernels (server/src/z_range_gen.c) against brute force,
   for every 3-bit box and every out-of-box cursor in [lo, hi]. `plant` mode corrupts one expected value and
   passes only if the comparison catches it, so the check is falsifiable (docs/CORE.md). */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "z_range_gen.h"
#include "morton2d_gen.h"

static int in_box(uint32_t xlo, uint32_t xhi, uint32_t ylo, uint32_t yhi, uint32_t z) {
  uint32_t x = morton2d_x(z), y = morton2d_y(z);
  return xlo <= x && x <= xhi && ylo <= y && y <= yhi;
}

/* least in-box code >= zc (0xffffffff if none), greatest in-box code <= zc (0 if none). */
static uint32_t brute_bigmin(uint32_t xlo, uint32_t xhi, uint32_t ylo, uint32_t yhi, uint32_t zc) {
  uint32_t best = 0xffffffffu;
  for (uint32_t x = xlo; x <= xhi; x++)
    for (uint32_t y = ylo; y <= yhi; y++) {
      uint32_t z = morton2d(x, y);
      if (z >= zc && z < best) best = z;
    }
  return best;
}
static uint32_t brute_litmax(uint32_t xlo, uint32_t xhi, uint32_t ylo, uint32_t yhi, uint32_t zc) {
  uint32_t best = 0, seen = 0;
  for (uint32_t x = xlo; x <= xhi; x++)
    for (uint32_t y = ylo; y <= yhi; y++) {
      uint32_t z = morton2d(x, y);
      if (z <= zc && (!seen || z > best)) { best = z; seen = 1; }
    }
  return best;
}

int main(int argc, char **argv) {
  int plant = (argc > 1 && strcmp(argv[1], "plant") == 0);
  long cases = 0, mismatches = 0, planted = 0;
  for (uint32_t xlo = 0; xlo < 8; xlo++)
   for (uint32_t xhi = xlo; xhi < 8; xhi++)
    for (uint32_t ylo = 0; ylo < 8; ylo++)
     for (uint32_t yhi = ylo; yhi < 8; yhi++) {
       uint32_t lo = morton2d(xlo, ylo), hi = morton2d(xhi, yhi);
       for (uint32_t zc = lo; zc <= hi; zc++) {
         if (in_box(xlo, xhi, ylo, yhi, zc)) continue;   /* BIGMIN/LITMAX are called off the box */
         uint32_t wbig = brute_bigmin(xlo, xhi, ylo, yhi, zc);
         uint32_t wlit = brute_litmax(xlo, xhi, ylo, yhi, zc);
         if (plant && planted == 0) { wbig ^= 1u; planted = 1; }   /* corrupt one expected value */
         cases++;
         if (z_bigmin(lo, hi, zc) != wbig) mismatches++;
         if (z_litmax(lo, hi, zc) != wlit) mismatches++;
       }
     }
  if (plant) {
    if (mismatches > 0) { printf("control: planted defect caught (%ld cases)\n", cases); return 0; }
    printf("FAIL: planted defect not caught\n"); return 1;
  }
  if (mismatches == 0) { printf("z_range: all %ld 3-bit cases match\n", cases); return 0; }
  printf("FAIL: %ld mismatches in %ld cases\n", mismatches, cases); return 1;
}
