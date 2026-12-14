// Drive SimFdb through the IFdb seam: a block round-trips (set_block -> read_block), the per-player space
// round-trips (commit_prows -> read_prows), a same-colour overlap conflicts, and the inject-fail lane fires.
// Falsifiable: `plant` makes the two blocks guard disjoint cells, so the control (expect a conflict) must NOT fire.
#include "sim_fdb.hpp"
#include <cstdio>
#include <cstring>

int main(int argc, char **argv) {
	bool plant = (argc > 1 && std::strcmp(argv[1], "plant") == 0);
	SimFdb db;
	IFdb &fdb = db;
	fdb.open("");
	fdb.reset();
	std::string packed;
	for (uint32_t i = 0; i < 4; i++) { uint8_t row[40] = {0}; std::memcpy(row, &i, 4); packed.append((char *)row, 40); }
	BlockTxn b;
	b.set_block(0, packed);
	fdb.start(b, fdb.read_version());
	bool f1 = fdb.finish(b);
	std::string out;
	fdb.read_block(0, out);
	bool block_ok = f1 && out == packed;
	uint8_t prow[40] = {0};
	uint32_t id = 7;
	std::memcpy(prow, &id, 4);
	fdb.commit_prows(0, 5, {{id, prow}}, {});
	std::string pw;
	fdb.read_prows(pw);
	bool prow_ok = pw.size() == 40 && std::memcmp(pw.data(), &id, 4) == 0;
	int64_t rv = fdb.read_version();
	BlockTxn x, y;
	x.set_block(10, packed);
	x.guard_cells(0, 100, 200);
	y.set_block(11, packed);
	y.guard_cells(0, plant ? 300 : 150, plant ? 400 : 250);
	fdb.start(x, rv);
	fdb.start(y, rv);
	uint64_t cc0 = fdb.colour_conflicts.load();
	fdb.finish(x);
	fdb.no_retry = true;
	bool fy = fdb.finish(y);
	bool conflicted = (fdb.colour_conflicts.load() > cc0) && !fy;
	fdb.no_retry = false;
	fdb.inject_every = 1;
	BlockTxn z;
	z.set_block(20, packed);
	fdb.start(z, fdb.read_version());
	uint64_t inj0 = fdb.injected.load();
	fdb.finish(z);
	bool injected = fdb.injected.load() > inj0;
	if (plant) {
		if (!conflicted) { std::printf("control: plant caught (disjoint guards did not conflict)\n"); return 0; }
		std::printf("FAIL: plant not caught\n");
		return 1;
	}
	if (block_ok && prow_ok && conflicted && injected) {
		std::printf("sim_fdb_iface: block and prow round-trip; same-colour overlap conflicts; inject-fail fires -- IFdb emulation works\n");
		return 0;
	}
	std::printf("FAIL: block_ok %d prow_ok %d conflicted %d injected %d\n", block_ok, prow_ok, conflicted, injected);
	return 1;
}
