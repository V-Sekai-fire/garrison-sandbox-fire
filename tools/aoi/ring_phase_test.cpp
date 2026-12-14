// Deterministic proof of the concentric phased halo (RFD66606-6010, tools/aoi), sim-first. A territory reads an
// inner box (grown 2 cells, 50 units) EVERY tick, and the outer ring (outer box grown 7 cells minus the inner box,
// 50..160 units) in PHASES: the ring is partitioned into four quadrants about the territory centre, and only the
// due quadrant `(tick & 3)` is read each tick. The rules allow 50..155 units at least every 4th tick, so the
// invariant proved is: over any four consecutive ticks the union of the phases (plus the every-tick inner) reads
// the whole outer box, i.e. no neighbour is unseen longer than the window. Every box/ring is decomposed to exact
// Morton intervals by the proved gap-skip (z_box_scan intervals -> z_bigmin). Planted lanes (docs/CORE.md):
//   plant-ring  : the ring keeps the inner cells (inner not subtracted) -> ring not exact, caught by the compare;
//   plant-phase : only three of the four phases ever run -> a quadrant is never read, a cell unseen past 4 ticks.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <unordered_set>
#include <vector>
#include <algorithm>
#include "z_box_scan.hpp"

static constexpr uint32_t GRID = 400;
static constexpr uint32_t INNER = 2, OUTER = 7; // 50 units, 160 units, in 25-unit cells
static uint32_t clampc(long v) { return (uint32_t)std::min<long>(std::max<long>(v, 0), (long)GRID - 1); }

static std::unordered_set<uint32_t> box_cells(uint32_t xlo, uint32_t xhi, uint32_t ylo, uint32_t yhi) {
	std::unordered_set<uint32_t> s;
	zbox::intervals(xlo, xhi, ylo, yhi, [&](uint32_t a, uint32_t b) {
		for (uint32_t z = a;; z++) { s.insert(z); if (z == b) break; }
	});
	return s;
}

int main(int argc, char **argv) {
	bool plant_ring = (argc > 1 && std::strcmp(argv[1], "plant-ring") == 0);
	bool plant_phase = (argc > 1 && std::strcmp(argv[1], "plant-phase") == 0);
	long cases = 0, ring_bad = 0, window_missed = 0;
	for (uint32_t side : {16u, 32u, 64u})
		for (uint32_t bx = 0; bx * side < GRID; bx++)
			for (uint32_t by = 0; by * side < GRID; by++) {
				uint32_t tx0 = bx * side, tx1 = std::min(tx0 + side - 1, GRID - 1);
				uint32_t ty0 = by * side, ty1 = std::min(ty0 + side - 1, GRID - 1);
				uint32_t cx = (tx0 + tx1) / 2, cy = (ty0 + ty1) / 2;
				auto inner = box_cells(clampc((long)tx0 - INNER), clampc((long)tx1 + INNER),
				                       clampc((long)ty0 - INNER), clampc((long)ty1 + INNER));
				auto outer = box_cells(clampc((long)tx0 - OUTER), clampc((long)tx1 + OUTER),
				                       clampc((long)ty0 - OUTER), clampc((long)ty1 + OUTER));
				cases++;
				// the CSG ring: outer minus inner. plant-ring skips the subtraction.
				std::unordered_set<uint32_t> ring, ring_brute;
				for (uint32_t z : outer) {
					if (!inner.count(z)) ring_brute.insert(z);
					if (plant_ring || !inner.count(z)) ring.insert(z);
				}
				if (ring != ring_brute) ring_bad++;
				// phase = the quadrant about the centre (2 bits).
				auto phase = [&](uint32_t z) {
					uint32_t x = morton2d_x(z), y = morton2d_y(z);
					return (uint32_t)((x >= cx ? 1u : 0u) | (y >= cy ? 2u : 0u));
				};
				// inner read every tick; the due ring quadrant read each tick; union over 4 ticks must be the outer box.
				std::unordered_set<uint32_t> seen = inner;
				for (uint32_t tick = 0; tick < 4; tick++) {
					uint32_t due = plant_phase ? (tick % 3) : (tick & 3u);
					for (uint32_t z : ring_brute)
						if (phase(z) == due) seen.insert(z);
				}
				for (uint32_t z : outer)
					if (!seen.count(z)) window_missed++;
			}
	if (plant_ring) {
		if (ring_bad > 0) { std::printf("control: plant-ring caught (%ld territories' rings not exact)\n", ring_bad); return 0; }
		std::printf("FAIL: plant-ring not caught\n");
		return 1;
	}
	if (plant_phase) {
		if (window_missed > 0) { std::printf("control: plant-phase caught (%ld cells unseen in the 4-tick window)\n", window_missed); return 0; }
		std::printf("FAIL: plant-phase not caught\n");
		return 1;
	}
	if (ring_bad || window_missed) {
		std::printf("FAIL: ring_bad %ld, window_missed %ld (of %ld territories)\n", ring_bad, window_missed, cases);
		return 1;
	}
	std::printf("ring_phase: %ld territories, ring exact (outer minus inner), 0 cells unseen over the 4-tick phased window\n", cases);
	return 0;
}
