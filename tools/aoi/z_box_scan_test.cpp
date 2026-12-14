// Falsifiable check of the gap-skipping Morton-box scan (server/src/z_box_scan.hpp), the loop that drives the
// proved BIGMIN kernel on the AOI read path (RFD66606-6010, step 10b). For every 3-bit box [xlo,xhi]x[ylo,yhi]
// (square and non-square):
//   dense  - a driver holding every code in [lo,hi] once: the scan must visit exactly the in-box codes, in
//            Morton order, and must jump each gap run in one seek (seeks == gap runs, far below the gap-code count);
//   multi  - a driver holding every in-box code TWICE (two players a cell): the scan must visit each in-box code
//            twice, in order, so cells with several keys are not cut short by the code-to-code advance.
// `plant` mode drops one expected visit and passes only if the mismatch is caught, so the check can fail (docs/CORE.md).
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <vector>
#include <algorithm>
#include "z_box_scan.hpp"

// A driver over a sorted vector of present codes (ties allowed = several keys a cell): next() walks it, seek(code)
// repositions to the least code >= `code`.
struct VecDriver {
	const std::vector<uint32_t> &v;
	size_t i = 0;
	void seek(uint32_t code) { i = (size_t)(std::lower_bound(v.begin(), v.end(), code) - v.begin()); }
	bool next(uint32_t &z) {
		if (i >= v.size()) return false;
		z = v[i++];
		return true;
	}
};

int main(int argc, char **argv) {
	bool plant = (argc > 1 && std::strcmp(argv[1], "plant") == 0);
	long boxes = 0, mismatches = 0;
	bool planted = false;
	uint64_t inbox_total = 0, seeks_total = 0, gaps_total = 0;
	for (uint32_t xlo = 0; xlo < 8; xlo++)
		for (uint32_t xhi = xlo; xhi < 8; xhi++)
			for (uint32_t ylo = 0; ylo < 8; ylo++)
				for (uint32_t yhi = ylo; yhi < 8; yhi++) {
					uint32_t lo = morton2d(xlo, ylo), hi = morton2d(xhi, yhi);
					std::vector<uint32_t> want; // the in-box codes in [lo, hi], in order
					for (uint32_t z = lo; z <= hi; z++)
						if (zbox::in_box(xlo, xhi, ylo, yhi, z)) want.push_back(z);
					boxes++;
					inbox_total += want.size();
					gaps_total += ((uint64_t)hi - lo + 1) - want.size();

					// dense: every code present once.
					std::vector<uint32_t> dense;
					for (uint32_t z = lo; z <= hi; z++) dense.push_back(z);
					VecDriver dd{dense};
					std::vector<uint32_t> got;
					zbox::Counts c = zbox::scan(xlo, xhi, ylo, yhi, dd, [&](uint32_t z) { got.push_back(z); });
					seeks_total += c.seeks;

					// multi: every in-box code present twice.
					std::vector<uint32_t> multi;
					for (uint32_t z : want) { multi.push_back(z); multi.push_back(z); }
					std::sort(multi.begin(), multi.end());
					VecDriver md{multi};
					std::vector<uint32_t> gotm;
					zbox::scan(xlo, xhi, ylo, yhi, md, [&](uint32_t z) { gotm.push_back(z); });

					std::vector<uint32_t> want2;
					for (uint32_t z : want) { want2.push_back(z); want2.push_back(z); }

					// intervals: expand the emitted runs to codes, compare to the in-box set.
					std::vector<uint32_t> fromiv;
					zbox::intervals(xlo, xhi, ylo, yhi, [&](uint32_t a, uint32_t b) {
						for (uint32_t z = a;; z++) {
							fromiv.push_back(z);
							if (z == b) break;
						}
					});

					if (plant && !planted && !want.empty()) { want.pop_back(); planted = true; } // drop one expected visit
					if (got != want || gotm != want2 || fromiv != want) mismatches++;
				}
	if (plant) {
		if (mismatches > 0) { std::printf("control: planted defect caught (%ld boxes)\n", boxes); return 0; }
		std::printf("FAIL: planted defect not caught\n");
		return 1;
	}
	if (mismatches == 0) {
		std::printf("z_box_scan: all %ld boxes visit exactly their in-box cells (single and double keyed); "
		            "%llu in-box reads, %llu gap runs skipped over %llu gap codes\n",
		            boxes, (unsigned long long)inbox_total, (unsigned long long)seeks_total,
		            (unsigned long long)gaps_total);
		return 0;
	}
	std::printf("FAIL: %ld boxes mismatched\n", mismatches);
	return 1;
}
