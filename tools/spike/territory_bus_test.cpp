// The SimFdb cheat code applied to the real FDB bus: N logical processes share ONE SimFdb and run the full
// N-dual-role round trip for a tick, deterministically, single-threaded -- so the intent -> territory -> result
// relay wiring (commit_intents/read_intents, commit_crows/read_crows_box, commit_results/read_results) is verified
// end to end before any cluster. Setup: players have a position (-> territory owner) and a connection (-> a random
// proc, as the bot's connect() scatters them). The round trip each tick:
//   1. connection owner writes each of its players' intents keyed by the player's TERRITORY, tagged with its proc;
//   2. territory owner reads its contiguous territory range of intents, "builds a view" (here: the player's id as
//      the 4-byte payload) and writes it to the result space keyed by the CONNECTION owner;
//   3. connection owner reads its own result range and must get back exactly its players.
// Invariant: every player's view round-trips conn -> territory -> conn, exactly once. Planted lane: the territory
// owner keys the result by its OWN proc instead of the connection owner, so the connection owner never sees it.
#include "sim_fdb.hpp"
#include <cstdio>
#include <cstring>
#include <vector>
#include <map>
#include <algorithm>
#include <array>

int main(int argc, char **argv) {
	bool plant = (argc > 1 && std::strcmp(argv[1], "plant") == 0);
	const int P = 8, N = 4000;
	const uint32_t MBITS = 9; uint64_t MC = (uint64_t)1 << (2 * MBITS);
	SimFdb db; db.open(""); db.reset();
	// deterministic players: territory cell + connection owner
	std::vector<uint32_t> tcell(N); std::vector<int> conn(N);
	uint64_t rng = 0xabcdef1234567ull; auto f=[&]{ rng=rng*6364136223846793005ull+1442695040888963407ull; return rng>>11; };
	for (int i=0;i<N;i++){ tcell[i]=(uint32_t)(f()%MC); conn[i]=(int)(f()%P); }

	// 1. each connection owner writes its players' intents keyed by territory (16 bytes: id,x,y,seq; here seq=conn).
	for (int p=0;p<P;p++){
		std::vector<std::pair<uint32_t,const uint8_t*>> sets; std::vector<std::array<uint8_t,16>> buf;
		std::vector<std::pair<uint32_t,uint32_t>> clears;
		for (int i=0;i<N;i++) if (conn[i]==p){ std::array<uint8_t,16> b{}; uint32_t id=i,cp=(uint32_t)p; std::memcpy(&b[0],&id,4); std::memcpy(&b[12],&cp,4); buf.push_back(b); }
		size_t k=0; for (int i=0;i<N;i++) if (conn[i]==p){ sets.push_back({tcell[i], buf[k++].data()}); }
		db.commit_intents(sets, clears);
	}
	// 2. each territory owner reads its range of intents, builds a view, writes result keyed by connection owner.
	for (int p=0;p<P;p++){
		uint32_t mlo=(uint32_t)((uint64_t)p*MC/P), mhi=(uint32_t)((uint64_t)(p+1)*MC/P)-1;
		std::string ib; db.read_intents(mlo,mhi,ib);
		std::vector<std::pair<int,std::pair<uint32_t,std::string>>> results;
		for (size_t o=0;o+16<=ib.size();o+=16){
			uint32_t id,cp; std::memcpy(&id,&ib[o],4); std::memcpy(&cp,&ib[o+12],4);
			std::string view((const char*)&id,4); // the "view": the player's id as payload
			int key_proc = plant ? p : (int)cp;    // plant: key by territory owner, not connection owner
			results.push_back({key_proc,{id,view}});
		}
		db.commit_results(results);
	}
	// 3. each connection owner reads its results; must get exactly its players.
	long missing=0, extra=0, total=0;
	for (int p=0;p<P;p++){
		std::vector<std::pair<uint32_t,std::string>> got; db.read_results(p,got);
		std::map<uint32_t,int> gotset; for (auto&[id,b]:got) gotset[id]++;
		for (int i=0;i<N;i++) if (conn[i]==p){ total++; if (!gotset.count(i)) missing++; }
		for (auto&[id,c]:gotset) if (conn[id]!=p) extra++;
	}
	if (plant){
		if (missing>0){ std::printf("control: plant caught (%ld of %ld views never reached their connection owner)\n", missing, total); return 0; }
		std::printf("FAIL: plant not caught\n"); return 1;
	}
	if (missing==0 && extra==0){
		std::printf("territory_bus: %d players, %d processes, one SimFdb | every view round-tripped conn->territory->conn (0 missing, 0 extra) -- the FDB bus wiring is correct end to end\n", N, P);
		return 0;
	}
	std::printf("FAIL: missing %ld, extra %ld\n", missing, extra); return 1;
}
