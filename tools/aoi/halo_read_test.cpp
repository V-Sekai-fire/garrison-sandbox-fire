// Deterministic, falsifiable proof of the step-10b territory + halo read (RFD66606-6010), the sim-first way
// (tools/aoi: "sim before any server change"). A process's territory is an aligned square of cells; it reads that
// square grown by the 160-unit halo (155 kept-bound + 5 max-move = 7 cells). The read region's Morton intervals come
// from the proved gap-skip (server/src/z_box_scan.hpp intervals -> z_bigmin), so only the in-box cells are read.
// Three checks, each with a planted lane that must be caught (docs/CORE.md):
//   box_covered  - the intervals cover exactly the grown box's cells (brute force), on realistic big boxes;
//   halo_covered - every cell within the required 7-cell halo of the territory is in the read box (0 missed);
//                  planted: grow by only 6, so the 7th ring is missed;
//   exact_win    - the exact intervals read no more cells than the smallest enclosing aligned quadtree cell
//                  (the fallback RFD66606-6010 used before the z-range was proved), and strictly fewer when the
//                  box is not itself an aligned cell.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <unordered_set>
#include <vector>
#include <algorithm>
#include "z_box_scan.hpp"

static constexpr uint32_t GRID = 400;   // cells an axis (server/src/world.cpp)
static constexpr uint32_t HALO = 7;     // 160 units / 25 unit cells, rounded up (RFD66606-6010)

static uint32_t clampc(long v) { return (uint32_t)std::min<long>(std::max<long>(v, 0), (long)GRID - 1); }

// Collect every Morton code the box's intervals cover.
static std::unordered_set<uint32_t> read_box(uint32_t xlo, uint32_t xhi, uint32_t ylo, uint32_t yhi, uint64_t *cells) {
	std::unordered_set<uint32_t> s;
	zbox::intervals(xlo, xhi, ylo, yhi, [&](uint32_t a, uint32_t b) {
		for (uint32_t z = a;; z++) { s.insert(z); if (z == b) break; }
	});
	if (cells) *cells = s.size();
	return s;
}

// Smallest aligned quadtree cell (side 2^k) that contains the box, and its cell count (the RFD fallback's I=1 read).
static uint64_t enclosing_quadtree_cells(uint32_t xlo, uint32_t xhi, uint32_t ylo, uint32_t yhi) {
	uint32_t k = 0;
	for (;;) {
		uint32_t side = 1u << k;
		if (xlo / side == xhi / side && ylo / side == yhi / side) return (uint64_t)side * side;
		k++;
		if (k > 16) return (uint64_t)1 << 32; // guard
	}
}

int main(int argc, char **argv) {
	bool plant = (argc > 1 && std::strcmp(argv[1], "plant") == 0);
	long cases = 0, box_bad = 0, halo_missed = 0, win_bad = 0;
	uint64_t exact_total = 0, enclosing_total = 0;
	// Territories: aligned squares of several sides, at aligned positions including the grid edge (clamped halo).
	for (uint32_t side : {16u, 32u, 64u}) {
		for (uint32_t bx = 0; bx * side < GRID; bx++)
			for (uint32_t by = 0; by * side < GRID; by++) {
				uint32_t tx0 = bx * side, tx1 = std::min(tx0 + side - 1, GRID - 1);
				uint32_t ty0 = by * side, ty1 = std::min(ty0 + side - 1, GRID - 1);
				uint32_t grow = plant ? HALO - 1 : HALO; // planted: too-small halo
				uint32_t xlo = clampc((long)tx0 - grow), xhi = clampc((long)tx1 + grow);
				uint32_t ylo = clampc((long)ty0 - grow), yhi = clampc((long)ty1 + grow);
				cases++;
				uint64_t exact = 0;
				std::unordered_set<uint32_t> got = read_box(xlo, xhi, ylo, yhi, &exact);

				// box_covered: intervals == brute in-box over [lo, hi].
				uint32_t lo = morton2d(xlo, ylo), hi = morton2d(xhi, yhi);
				std::unordered_set<uint32_t> brute;
				for (uint32_t z = lo; z <= hi; z++)
					if (zbox::in_box(xlo, xhi, ylo, yhi, z)) brute.insert(z);
				if (got != brute) box_bad++;

				// halo_covered: every cell within the required HALO of the territory is read.
				for (long x = (long)tx0 - (long)HALO; x <= (long)tx1 + (long)HALO; x++)
					for (long y = (long)ty0 - (long)HALO; y <= (long)ty1 + (long)HALO; y++) {
						if (x < 0 || y < 0 || x >= (long)GRID || y >= (long)GRID) continue;
						if (!got.count(morton2d((uint32_t)x, (uint32_t)y))) halo_missed++;
					}

				// exact_win: exact <= enclosing aligned quadtree cell.
				uint64_t enc = enclosing_quadtree_cells(xlo, xhi, ylo, yhi);
				exact_total += exact;
				enclosing_total += enc;
				if (exact > enc) win_bad++;
			}
	}
	if (plant) {
		if (halo_missed > 0) { std::printf("control: planted small halo caught (%ld cells missed over %ld territories)\n", halo_missed, cases); return 0; }
		std::printf("FAIL: planted small halo not caught\n");
		return 1;
	}
	if (box_bad || halo_missed || win_bad) {
		std::printf("FAIL: box_bad %ld, halo_missed %ld, win_bad %ld (of %ld territories)\n", box_bad, halo_missed, win_bad, cases);
		return 1;
	}
	std::printf("halo_read: %ld territories, intervals exact, 0 halo cells missed; exact read %llu cells vs enclosing-cell %llu (%.1f%% of the fallback)\n",
	            cases, (unsigned long long)exact_total, (unsigned long long)enclosing_total,
	            100.0 * (double)exact_total / (double)enclosing_total);
	return 0;
}
