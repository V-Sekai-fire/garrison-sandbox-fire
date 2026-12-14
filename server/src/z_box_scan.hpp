// Gap-skipping Morton-box scan (RFD66606-6010, step 10b). A viewer's AOI is an
// axis-aligned cell rectangle [xlo, xhi] x [ylo, yhi]; its cells are the Morton
// code span [lo, hi] = [morton(xlo, ylo), morton(xhi, yhi)] with gaps where the
// Z-curve leaves the rectangle. This walk reads the keys of the in-box cells and
// jumps over each gap in one seek with BIGMIN, the proved kernel
// (server/lean/GarrisonZRange.lean, z_range_gen.c): at a cursor that has left the
// box, z_bigmin is the least in-box code >= the cursor. The box may be non-square;
// the proof assumes only xlo <= xhi, ylo <= yhi and each axis < 65536.
//
// Hexagonal seam: the scan is generic over a Driver that yields present keys in
// (Morton code, tie-break) order. In the server the Driver is one FDB stream; in
// the test (tools/aoi) it is a sorted vector. A cell may hold several keys (several
// players), so the scan is key-granular, not code-granular, and the Driver is:
//   bool next(uint32_t &z);   // advance to the next present key; z = its Morton code; false at end
//   void seek(uint32_t code); // reposition so the next next() returns the least key with code >= `code`
// The scan reads the payload of the key just returned through the Driver itself
// (the visit callback closes over it).
#pragma once
#include <cstdint>
extern "C" {
#include "morton2d_gen.h"
#include "z_range_gen.h"
}

namespace zbox {

inline bool in_box(uint32_t xlo, uint32_t xhi, uint32_t ylo, uint32_t yhi, uint32_t z) {
	uint32_t x = morton2d_x(z), y = morton2d_y(z);
	return xlo <= x && x <= xhi && ylo <= y && y <= yhi;
}

// Counts the scan makes: `next` the keys it pulled from the driver, `seeks` the
// gap jumps (one a gap run, driven by BIGMIN), so a dense driver pulls the in-box
// keys plus one jump a gap run, never a key a gap code.
struct Counts {
	uint64_t next = 0, seeks = 0;
};

// Visit every present key whose cell (x, y) lies in the box, in Morton order.
template <class Driver, class Visit>
inline Counts scan(uint32_t xlo, uint32_t xhi, uint32_t ylo, uint32_t yhi, Driver &d, Visit visit) {
	uint32_t lo = morton2d(xlo, ylo), hi = morton2d(xhi, yhi);
	Counts c;
	d.seek(lo);
	uint32_t z;
	while (d.next(z)) {
		c.next++;
		if (z > hi) break; // past the box's code span
		if (in_box(xlo, xhi, ylo, yhi, z)) {
			visit(z); // the driver holds this key's payload
		} else {
			// z is a gap code in [lo, hi]: jump to the next in-box code (proved >= z, in box, <= hi).
			d.seek(z_bigmin(lo, hi, z));
			c.seeks++;
		}
	}
	return c;
}

// Decompose the box into its maximal runs of consecutive in-box Morton codes, as [a, b] inclusive, in order, with
// no driver and no data: the proved gap-skip (z_bigmin) jumps each run of out-of-box codes the Z-curve leaves in
// [lo, hi], and a run of in-box codes is stepped to its end. This is the FDB read plan: one get_range a run reads
// only the in-box cells, so the out-of-box present cells in the span are never transferred. emit(a, b) a run.
template <class Emit>
inline Counts intervals(uint32_t xlo, uint32_t xhi, uint32_t ylo, uint32_t yhi, Emit emit) {
	uint32_t lo = morton2d(xlo, ylo), hi = morton2d(xhi, yhi);
	Counts c;
	uint32_t cursor = lo;
	for (;;) {
		if (!in_box(xlo, xhi, ylo, yhi, cursor)) { // a gap: jump to the next in-box code (proved >= cursor, in box, <= hi)
			cursor = z_bigmin(lo, hi, cursor);
			c.seeks++;
		}
		uint32_t a = cursor, b = cursor;
		while (b < hi && in_box(xlo, xhi, ylo, yhi, b + 1)) b++; // step to the end of this in-box run
		emit(a, b);
		c.next++;
		if (b >= hi) break;
		cursor = b + 1; // b + 1 has left the box; the loop jumps it
	}
	return c;
}

} // namespace zbox
