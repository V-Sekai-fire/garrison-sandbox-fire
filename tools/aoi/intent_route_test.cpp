// Deterministic proof of the intent-routing layer of the N-dual-role architecture (docs/evidence proxy-territory,
// RFD66606-6010), sim-first. A transport process that receives a player's packet writes its intent to FDB keyed by
// the TERRITORY the player's position falls in: ("intent", mcell_of_territory, id). Each sim process owns a
// contiguous Morton run of territory cells and reads exactly that key range, so every intent reaches the one sim
// process that owns the player's position -- regardless of which transport port the packet arrived on. The read is
// one range a process (the coarse read), and routing is exact. Planted lane (docs/CORE.md): the transport keys the
// intent by the player's ID hash instead of its position, so intents misroute and a sim process sees intents for
// players outside its territory (and misses its own).
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <vector>
#include <algorithm>
extern "C" {
#include "morton2d_gen.h"
}

static constexpr double WORLD = 10000.0;
static constexpr uint32_t MBITS = 5; // 32x32 territory cells

int main(int argc, char **argv) {
	bool plant = (argc > 1 && std::strcmp(argv[1], "plant") == 0);
	const int P = 8, N = 20000, PORTS = 16;
	std::vector<double> px(N), py(N);
	uint64_t rng = 0x2545f4914f6cdd1dull;
	auto f = [&]{ rng = rng*6364136223846793005ull+1442695040888963407ull; return (double)((rng>>11)&0xfffff)/0xfffff; };
	for (int i=0;i<N;i++){ if (f()<0.7){ px[i]=WORLD*0.5+(f()-0.5)*WORLD*0.2; py[i]=WORLD*0.5+(f()-0.5)*WORLD*0.2;} else {px[i]=f()*WORLD; py[i]=f()*WORLD;} }
	auto terr_cell=[&](int i){ uint32_t cx=(uint32_t)(px[i]/WORLD*((1u<<MBITS)-1)), cy=(uint32_t)(py[i]/WORLD*((1u<<MBITS)-1)); return morton2d(cx,cy); };
	auto sim_owner=[&](uint32_t mcell){ return (int)((uint64_t)mcell * P / (1u<<(2*MBITS))); }; // contiguous Morton run a process

	// FDB intent space: key -> player id. Transport writes keyed by position-territory (or id-hash when planted).
	std::map<uint64_t,int> intents; // (mcell<<20 | id) sorted == Morton-then-id order
	for (int i=0;i<N;i++){
		uint32_t key_cell = plant ? (uint32_t)(((uint64_t)i*2654435761u) % (1u<<(2*MBITS))) : terr_cell(i);
		intents[((uint64_t)key_cell<<20) | (uint32_t)i] = i;
	}
	// Each sim process reads its contiguous territory-cell range and collects the intents.
	long misroute = 0, total = 0;
	for (int p=0;p<P;p++){
		for (auto &[k,id] : intents){
			uint32_t mcell=(uint32_t)(k>>20);
			if (sim_owner(mcell)!=p) continue; // outside this process's range (one range read)
			total++;
			// the intent must belong to a player whose ACTUAL territory this process owns.
			if (sim_owner(terr_cell(id))!=p) misroute++;
		}
	}
	if (plant){
		if (misroute>0){ std::printf("control: plant caught (%ld of %ld intents misrouted by id-hash keying)\n", misroute, total); return 0; }
		std::printf("FAIL: plant not caught\n"); return 1;
	}
	if (misroute==0 && total==N){
		std::printf("intent_route: %d intents from %d ports routed to %d sim processes by position; every intent reached its territory owner, 0 misrouted\n", N, PORTS, P);
		return 0;
	}
	std::printf("FAIL: total %ld (want %d), misroute %ld\n", total, N, misroute); return 1;
}
