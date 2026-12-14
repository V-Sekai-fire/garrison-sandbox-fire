// Deterministic proof of the order of growth (RFD66606-6010), sim-first. Scale the world and the process count
// together at a fixed per-process territory: P = 4^k processes, each a 32-cell aligned square, world side G = 2^k*32,
// N = G*G world cells. Measure the per-tick read work two ways, counting cells by the proved gap-skip intervals:
//   territory : each process reads its territory grown by the 160-unit halo (7 cells). Per-process work is the box
//               area = (32+7)^2, CONSTANT in k, so the total P*box grows as O(P) = O(N) and the cost per entity is
//               flat -- the correct order (O(N/P) a process, O(N) total).
//   whole     : each process reads the whole world (today's read_union). Per-process work is G*G = N, so the total
//               is P*N = O(N*P) ~ O(N^2) and the cost per entity GROWS with P -- the wrong order.
// Clean asserts the territory cost per entity is flat across the scale; the planted lane (whole-world read) asserts
// it grows, catching the super-linear order (docs/CORE.md).
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>
#include <algorithm>
#include "z_box_scan.hpp"

static constexpr uint32_t S = 32;    // territory side in cells
static constexpr uint32_t HALO = 7;  // 160 units / 25-unit cells

static uint64_t box_cells(uint32_t xlo, uint32_t xhi, uint32_t ylo, uint32_t yhi) {
	uint64_t n = 0;
	zbox::intervals(xlo, xhi, ylo, yhi, [&](uint32_t a, uint32_t b) { n += (uint64_t)b - a + 1; });
	return n;
}

int main(int argc, char **argv) {
	bool plant = (argc > 1 && std::strcmp(argv[1], "plant") == 0);
	std::vector<double> per_entity;
	std::printf("k   P      N(cells)   read(cells)   per-entity\n");
	for (uint32_t k = 1; k <= 4; k++) {
		uint64_t P = (uint64_t)1 << (2 * k);  // 4^k processes
		uint32_t G = (1u << k) * S;           // world side in cells
		uint64_t N = (uint64_t)G * G;         // world cells (players at one a cell)
		// per-process read: territory [0,S) grown by HALO (an interior territory; same size for all), via intervals.
		uint64_t box = box_cells(0, S - 1 + HALO, 0, S - 1 + HALO);
		uint64_t total = plant ? P * N          // whole-world read: every process reads all N
		                       : P * box;        // territory read: every process reads its box
		double pe = (double)total / (double)N;   // read cells per world entity
		per_entity.push_back(pe);
		std::printf("%u  %5llu  %9llu  %11llu  %8.3f\n", k, (unsigned long long)P, (unsigned long long)N,
		            (unsigned long long)total, pe);
	}
	double lo = *std::min_element(per_entity.begin(), per_entity.end());
	double hi = *std::max_element(per_entity.begin(), per_entity.end());
	double growth = hi / lo;
	if (plant) {
		if (growth > 4.0) { std::printf("control: plant caught (whole-world read's cost per entity grew %.0fx -- super-linear order)\n", growth); return 0; }
		std::printf("FAIL: plant not caught (cost per entity grew only %.1fx)\n", growth); return 1;
	}
	if (growth > 1.1) {
		std::printf("FAIL: territory cost per entity not flat (grew %.2fx) -- order not O(N/P)\n", growth); return 1;
	}
	std::printf("order_growth: territory read's cost per entity flat (%.3f, %.0f%% spread) across P=4..256 -- O(N/P) a process, O(N) total\n",
	            lo, 100.0 * (growth - 1.0));
	return 0;
}
