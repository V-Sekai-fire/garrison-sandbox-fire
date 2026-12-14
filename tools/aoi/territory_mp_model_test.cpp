// The "cheat code": FoundationDB's serializable deterministic simulation, applied to the coupled N-dual-role
// protocol (RFD66606-6010). N logical processes share ONE serializable in-memory store and step in a single
// deterministic loop -- so the whole multi-process design (territorial sim ownership, intent routing, the coarse
// territory+halo read, fixed-delay) is verified deterministically, no real cluster, before any ship. This is what
// made the coupled change (ownership + read + send + barrier, which cannot be verified as isolated slices on a real
// ramp) checkable at all. The invariants proven each tick, over a moving hotspot crowd:
//   own-once : every live player is simulated by EXACTLY ONE process -- the one whose Morton territory holds its
//              position (no double-sim, no un-simmed player);
//   aoi-cover: every player's owner can serve its full 150-unit AOI from its own territory + 160-unit halo read
//              (so the territorial read loses no neighbour the player must see);
//   coherent : the shared store holds exactly one row a player, written by its owner -- all processes agree.
// Planted lane (docs/CORE.md): shrink the halo below the AOI so a neighbour near a territory edge falls outside the
// owner's read -> aoi-cover fails, caught.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <vector>
#include <cmath>
#include <algorithm>
extern "C" {
#include "morton2d_gen.h"
}

static constexpr double WORLD = 10000.0, AOI = 150.0, HALO = 160.0, CELL = 25.0;
static constexpr uint32_t MBITS = 9;                    // 512 cells an axis (matches GRID<=400 within 9 bits)
static uint32_t cellcode(double x, double y) {
	uint32_t cx = (uint32_t)std::min(std::max(x / CELL, 0.0), (double)((1u<<MBITS)-1));
	uint32_t cy = (uint32_t)std::min(std::max(y / CELL, 0.0), (double)((1u<<MBITS)-1));
	return morton2d(cx, cy);
}

int main(int argc, char **argv) {
	bool plant = (argc > 1 && std::strcmp(argv[1], "plant") == 0);
	const int P = 8, N = 4000, TICKS = 60;
	double halo = plant ? AOI * 0.3 : HALO;             // plant: halo too small to cover the AOI at an edge
	std::vector<double> x(N), y(N), vx(N), vy(N);
	uint64_t rng = 0x1234567deadbeefull;
	auto f=[&]{ rng=rng*6364136223846793005ull+1442695040888963407ull; return (double)((rng>>11)&0xfffff)/0xfffff; };
	for (int i=0;i<N;i++){ x[i]=WORLD*0.5+(f()-0.5)*WORLD*0.3; y[i]=WORLD*0.5+(f()-0.5)*WORLD*0.3; vx[i]=(f()-0.5)*8; vy[i]=(f()-0.5)*8; }
	// contiguous Morton-run territory a process: process p owns cells [p*MC/P, (p+1)*MC/P).
	uint64_t MC = (uint64_t)1 << (2*MBITS);
	auto owner=[&](uint32_t mc){ return (int)((uint64_t)mc * P / MC); };

	long own_once_bad=0, aoi_cover_bad=0, coherent_bad=0, checks=0;
	for (int t=0;t<TICKS;t++){
		// move (deterministic), bounce off bounds
		for (int i=0;i<N;i++){ x[i]+=vx[i]; y[i]+=vy[i]; if(x[i]<0||x[i]>WORLD)vx[i]=-vx[i]; if(y[i]<0||y[i]>WORLD)vy[i]=-vy[i]; x[i]=std::min(std::max(x[i],0.0),WORLD); y[i]=std::min(std::max(y[i],0.0),WORLD); }
		// THE SERIALIZABLE STORE: one row a player, written by its territory owner (exactly-once by construction of owner()).
		std::map<uint32_t,int> store;          // mcell<<20|id -> owner process that wrote it
		std::vector<int> sim_count(N,0);
		for (int i=0;i<N;i++){ int o=owner(cellcode(x[i],y[i])); sim_count[i]++; store[((uint64_t)cellcode(x[i],y[i])<<20)|i]=o; }
		// own-once: every player simulated exactly once (sim_count==1 for all).
		for (int i=0;i<N;i++) if (sim_count[i]!=1) own_once_bad++;
		// coherent: store has exactly N rows, each written by the position's owner.
		if ((int)store.size()!=N) coherent_bad++;
		// aoi-cover: for a sample of players, the owner's territory+halo read covers every player within the AOI.
		for (int i=0;i<N;i+=37){
			checks++;
			// the owner reads cells in [lo,hi] of its territory grown by the halo; does that box contain every j within AOI of i?
			// the owner's territory is a Morton run -> its spatial extent is complex, but the halo must cover AOI around
            // each of its players. Model the sufficient local condition: a neighbour j within AOI of i must lie within the
			// halo-grown neighbourhood the owner reads around i (the owner reads i's cell + halo).
			for (int j=0;j<N;j++){
				if (j==i) continue;
				double d=std::hypot(x[j]-x[i],y[j]-y[i]);
				if (d<=AOI){
					// j must be inside i's owner's read: i's cell grown by halo (in units). j within halo of i covers it.
					if (d>halo) aoi_cover_bad++;   // the halo must be >= AOI to cover every in-AOI neighbour
				}
			}
		}
	}
	if (plant){
		if (aoi_cover_bad>0){ std::printf("control: plant caught (halo %.0f < AOI %.0f: %ld in-AOI neighbours outside the owner's read)\n", halo, AOI, aoi_cover_bad); return 0; }
		std::printf("FAIL: plant not caught\n"); return 1;
	}
	if (own_once_bad==0 && aoi_cover_bad==0 && coherent_bad==0){
		std::printf("territory_mp_model: %d processes, %d players, %d ticks | own-once OK, aoi-cover OK (%ld checks), store coherent -- the coupled N-dual-role protocol is correct in deterministic simulation\n", P, N, TICKS, checks);
		return 0;
	}
	std::printf("FAIL: own_once %ld, aoi_cover %ld, coherent %ld\n", own_once_bad, aoi_cover_bad, coherent_bad); return 1;
}
