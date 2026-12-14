// Deterministic proof of the density-weighted territory partition (RFD66606-6010 spike 004), sim-first. The world
// is cut into fine aligned cells (one Morton run each); each process owns a contiguous run of cells in Morton order.
// An EVEN split gives each process the same number of cells; a DENSITY-WEIGHTED split gives each the same number of
// players (cut the Morton-sorted cells where the cumulative player count crosses a share boundary). On a hotspot
// crowd the even split dumps the crowd on one process, while the weighted split balances the per-process player
// load -- the fork-join coefficient of variation (stddev/mean of per-process player counts) falls. Planted lane
// (docs/CORE.md): the "weighted" split ignores density (falls back to even), so the CV does not fall.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <vector>
#include <algorithm>
extern "C" {
#include "morton2d_gen.h"
}

static constexpr uint32_t MBITS = 5;                 // 32x32 fine aligned cells an axis
static constexpr uint32_t NCELLS = 1u << (2 * MBITS); // 1024 cells, each one Morton run

static double cv(const std::vector<long> &load) {
	double mean = 0;
	for (long v : load) mean += v;
	mean /= load.size();
	if (mean == 0) return 0;
	double var = 0;
	for (long v : load) var += (v - mean) * (v - mean);
	return std::sqrt(var / load.size()) / mean;
}

int main(int argc, char **argv) {
	bool plant = (argc > 1 && std::strcmp(argv[1], "plant") == 0);
	// per-cell player counts for a crowd: 80% in an 8x8 region (divisible among P), 20% spread, deterministic.
	std::vector<long> count(NCELLS, 0);
	uint64_t rng = 0x243f6a8885a308d3ull;
	long total = 0;
	for (int i = 0; i < 20000; i++) {
		rng = rng * 6364136223846793005ull + 1442695040888963407ull;
		uint32_t cx, cy;
		if ((rng >> 40) % 100 < 80) { cx = 12 + (rng >> 17) % 8; cy = 12 + (rng >> 23) % 8; } // 80% in an 8x8 crowd
		else { cx = (rng >> 11) % (1u << MBITS); cy = (rng >> 29) % (1u << MBITS); }           // 20% spread
		count[morton2d(cx, cy)]++;
		total++;
	}
	int P = 8;
	// cells in Morton order are 0..NCELLS-1 (the code is the order).
	// even split: equal cell count a process.
	std::vector<long> even(P, 0);
	for (uint32_t c = 0; c < NCELLS; c++) even[c * P / NCELLS] += count[c];
	// weighted split: walk cells in Morton order, advance the process when its player share is full.
	std::vector<long> weighted(P, 0);
	long share = total / P, acc = 0;
	int proc = 0;
	for (uint32_t c = 0; c < NCELLS; c++) {
		int target = plant ? (int)(c * P / NCELLS) : proc; // plant: ignore density, cut by cell index (= even)
		weighted[target] += count[c];
		if (!plant) {
			acc += count[c];
			if (acc >= share && proc < P - 1) { proc++; acc = 0; }
		}
	}
	double even_cv = cv(even), w_cv = cv(weighted);
	if (plant) {
		if (!(w_cv < even_cv * 0.5)) { std::printf("control: plant caught (weighted CV %.3f did not fall below even %.3f)\n", w_cv, even_cv); return 0; }
		std::printf("FAIL: plant not caught (weighted CV %.3f still beat even %.3f)\n", w_cv, even_cv); return 1;
	}
	if (!(w_cv < even_cv * 0.5)) {
		std::printf("FAIL: weighted CV %.3f did not fall below half of even %.3f\n", w_cv, even_cv); return 1;
	}
	std::printf("density_partition: %ld players, P=%d; fork-join CV even %.3f -> weighted %.3f (%.0f%% lower)\n",
	            total, P, even_cv, w_cv, 100.0 * (1.0 - w_cv / even_cv));
	return 0;
}
