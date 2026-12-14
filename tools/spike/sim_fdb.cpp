// Spike: a deterministic in-process FoundationDB emulation (RFD66606-6009), the FlowRV discipline applied to FDB --
// emulate the store behind a seam and run the commit logic single-threaded and deterministically, so the realtime
// rule "do not allow slow commits; never time-travel" is an assertion, not a flaky ramp artifact. Modern FDB Flow
// is C++20 coroutines (no actorcompiler); this spike models only the transaction semantics the layer needs: an MVCC
// versioned store, strict-serializable read/write conflict ranges, and buggify (a commit may time out and still land
// later -- FDB's documented rule). The server writes each row with its tick and adds its writes as read-conflict
// ranges (as fdb_layer does), so a late-landing stale commit is refused by conflict detection and can never
// overwrite a newer tick. Falsifiable: `plant` drops the read-conflict on writes (a snapshot-style commit), so a
// stale late commit lands over a newer one and the no-time-travel assertion catches the rewind (docs/CORE.md).
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <vector>
#include <string>

struct SimFdb {
	uint64_t cv = 0;                              // committed version
	std::map<int, uint64_t> last_write_ver;       // key -> version it was last written
	std::map<int, uint32_t> store_tick;           // key -> the tick currently committed for it
	bool read_conflict_on_writes = true;          // fdb_layer adds a block's writes as read-conflict ranges
	// A commit: writes {key -> tick} read at rv. Returns the new version, or 0 for not_committed (a conflict:
	// another commit wrote one of these keys after rv). With read_conflict_on_writes, the writes are also reads.
	uint64_t commit(uint64_t rv, const std::vector<std::pair<int, uint32_t>> &writes) {
		if (read_conflict_on_writes)
			for (auto &[k, t] : writes) {
				auto it = last_write_ver.find(k);
				if (it != last_write_ver.end() && it->second > rv) return 0; // conflict -> not_committed
			}
		cv++;
		for (auto &[k, t] : writes) { store_tick[k] = t; last_write_ver[k] = cv; }
		return cv;
	}
};

// A simple deterministic RNG (seeded), so a run is reproducible.
struct Rng {
	uint64_t s;
	uint64_t next() { s = s * 6364136223846793005ull + 1442695040888963407ull; return s >> 17; }
	bool chance(int pct) { return (int)(next() % 100) < pct; }
};

int main(int argc, char **argv) {
	bool plant = (argc > 1 && std::strcmp(argv[1], "plant") == 0);
	long seeds = 0, rewinds = 0;

	for (uint64_t seed = 1; seed <= 200; seed++) {
		SimFdb db; db.read_conflict_on_writes = !plant; Rng rng{seed};
		const int KEYS = 8;
		std::map<int, uint32_t> committed; // last committed tick per key, as observed
		struct Late { uint64_t rv; std::vector<std::pair<int, uint32_t>> writes; };
		std::vector<Late> late;
		auto apply = [&](uint64_t rv, std::vector<std::pair<int,uint32_t>> &w) {
			std::map<int,uint32_t> before = db.store_tick;
			uint64_t v = db.commit(rv, w);
			if (v) for (auto &[k, t] : w) {
				if (committed.count(k) && t < committed[k]) rewinds++; // a stale tick landed over a newer -> rewind
				committed[k] = db.store_tick[k];
			}
			(void)before;
		};
		for (uint32_t tick = 1; tick <= 100; tick++) {
			std::vector<Late> still;
			for (auto &l : late) { if (rng.chance(50)) apply(l.rv, l.writes); else still.push_back(l); }
			late.swap(still);
			uint64_t rv = db.cv;
			std::vector<std::pair<int,uint32_t>> writes;
			for (int k = 0; k < KEYS; k++) writes.push_back({k, tick});
			if (rng.chance(25)) late.push_back({rv, writes}); else apply(rv, writes);
		}
		seeds++;
	}
	if (plant) {
		if (rewinds > 0) { std::printf("control: plant caught (%ld rewinds -- a stale commit landed over a newer tick)\n", rewinds); return 0; }
		std::printf("FAIL: plant not caught (no rewind seen)\n"); return 1;
	}
	if (rewinds > 0) { std::printf("FAIL: %ld rewinds over %ld seeds -- the layer time-travelled\n", rewinds, seeds); return 1; }
	std::printf("sim_fdb: %ld buggify seeds, abandoned slow commits never rewound a newer tick (conflict ranges refuse the stale late commit)\n", seeds);
	return 0;
}
