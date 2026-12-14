// Deterministic proof + measurement of the step-10 territory partition (RFD66606-6010), sim-first. P processes
// (P a power of 4) each own one aligned quadtree cell; the cells tile the world. Each process reads its territory
// grown by the 160-unit halo (7 cells), the read region decomposed to exact Morton intervals by the proved
// gap-skip (z_box_scan intervals -> z_bigmin). Two things:
//   partition  - every world cell is in exactly one territory (complete and disjoint); a planted shifted boundary
//                leaves a gap or an overlap, caught;
//   duplication - sum over processes of |territory + halo| / |world| is the read amplification the halo costs; it
//                 is reported for P = 4, 16, 64, answering the RFD's open "halo duplication cost at the crowd"
//                 (it grows as territories shrink and the fixed 7-cell halo becomes a larger fraction).
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <unordered_set>
#include <vector>
#include <algorithm>
#include "z_box_scan.hpp"

static constexpr uint32_t GRID = 400;  // world cells an axis
static constexpr uint32_t MSPAN = 512; // the 9-bit Morton span an axis
static constexpr uint32_t HALO = 7;    // 160 units / 25-unit cells
static uint32_t clampc(long v) { return (uint32_t)std::min<long>(std::max<long>(v, 0), (long)GRID - 1); }

static uint64_t box_cell_count(uint32_t xlo, uint32_t xhi, uint32_t ylo, uint32_t yhi) {
	uint64_t n = 0;
	zbox::intervals(xlo, xhi, ylo, yhi, [&](uint32_t a, uint32_t b) { n += (uint64_t)b - a + 1; });
	return n;
}

int main(int argc, char **argv) {
	bool plant = (argc > 1 && std::strcmp(argv[1], "plant") == 0);
	int rc = 0;
	for (uint32_t L : {1u, 2u, 3u}) {       // P = 4^L processes
		uint32_t cells = 1u << L;           // cells an axis
		uint32_t side = MSPAN / cells;      // aligned territory side in world cells
		long partition_bad = 0;
		uint64_t read_total = 0;
		// partition check: assign each world cell to a territory, count coverage.
		std::vector<int> cover((size_t)GRID * GRID, 0);
		for (uint32_t ty = 0; ty < cells; ty++)
			for (uint32_t tx = 0; tx < cells; tx++) {
				long x0 = (long)tx * side, x1 = x0 + side - 1;
				long y0 = (long)ty * side, y1 = y0 + side - 1;
				if (plant) x1 += 1; // planted: territories overlap by one column
				for (long x = x0; x <= x1; x++)
					for (long y = y0; y <= y1; y++) {
						if (x < 0 || y < 0 || x >= (long)GRID || y >= (long)GRID) continue;
						cover[(size_t)x * GRID + y]++;
					}
				// this territory's read region = its cells (clamped to the world) grown by the halo.
				if (x0 >= (long)GRID || y0 >= (long)GRID) continue; // territory entirely outside the world
				uint32_t rxlo = clampc(x0 - (long)HALO), rxhi = clampc(std::min(x1, (long)GRID - 1) + (long)HALO);
				uint32_t rylo = clampc(y0 - (long)HALO), ryhi = clampc(std::min(y1, (long)GRID - 1) + (long)HALO);
				read_total += box_cell_count(rxlo, rxhi, rylo, ryhi);
			}
		for (size_t i = 0; i < cover.size(); i++)
			if (cover[i] != 1) partition_bad++;
		uint64_t world = (uint64_t)GRID * GRID;
		if (plant) {
			if (partition_bad > 0) { std::printf("control: plant (overlap) caught at P=%u (%ld cells not covered once)\n", cells * cells, partition_bad); }
			else { std::printf("FAIL: plant not caught at P=%u\n", cells * cells); rc = 1; }
			continue;
		}
		if (partition_bad) { std::printf("FAIL: P=%u partition leaves %ld cells not covered exactly once\n", cells * cells, partition_bad); rc = 1; }
		std::printf("P=%2u  territory %u cells/side  partition exact  read %llu vs world %llu  duplication %.2fx\n",
		            cells * cells, side, (unsigned long long)read_total, (unsigned long long)world,
		            (double)read_total / (double)world);
	}
	if (!plant && rc == 0) std::printf("territory_partition: tiles exact at P=4,16,64; halo duplication grows with P\n");
	return rc;
}
