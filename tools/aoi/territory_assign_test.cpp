// Deterministic proof that the per-process working set is bounded by HOW players are assigned to processes, not by
// the ghost AOI filter alone (RFD66606-6010, step 10b; the filter is server/src/world.cpp --territory-read). Each
// process reads the world and materializes only ghosts within its owned players' AOI box (bounds grown by
// AOI_KEEP). The box area -- the per-process working set -- depends on the assignment:
//   territory : assign a player to the process owning its Morton cell (a contiguous Morton run a process). Owned
//               players cluster spatially, so the box is O(territory + halo), a small fraction of the world.
//   flowhash  : assign by a hash of the player id (what SO_REUSEPORT does by connection flow). Owned players
//               scatter across the map, so every process's box is ~the whole world and the filter skips ~nothing.
// Clean asserts territory's mean box area is a small fraction of the world AND far below flowhash's. Planted lane:
// "territory" uses the id hash too (ignores position), so its box no longer shrinks -- caught (docs/CORE.md).
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>
#include <algorithm>
#include <functional>
extern "C" {
#include "morton2d_gen.h"
}

static constexpr double WORLD = 10000.0;  // world units an axis (Tidepool map scale)
static constexpr double AOI_KEEP = 155.0;
static constexpr uint32_t MBITS = 5;       // 32x32 Morton cells for the territory partition

int main(int argc, char **argv) {
	bool plant = (argc > 1 && std::strcmp(argv[1], "plant") == 0);
	const int P = 8, N = 20000;
	// a deterministic crowd: 70% in a central cluster, 30% spread (a hotspot world).
	std::vector<double> px(N), py(N);
	uint64_t rng = 0x9e3779b97f4a7c15ull;
	auto nxt = [&]{ rng = rng*6364136223846793005ull+1442695040888963407ull; return (double)((rng>>11)&0xfffff)/0xfffff; };
	for (int i=0;i<N;i++){
		if (nxt() < 0.70) { px[i]=WORLD*0.5+(nxt()-0.5)*WORLD*0.15; py[i]=WORLD*0.5+(nxt()-0.5)*WORLD*0.15; }
		else { px[i]=nxt()*WORLD; py[i]=nxt()*WORLD; }
	}
	auto owner_territory=[&](int i)->int{
		uint32_t cx=(uint32_t)(px[i]/WORLD*((1u<<MBITS)-1)), cy=(uint32_t)(py[i]/WORLD*((1u<<MBITS)-1));
		uint32_t code=morton2d(cx,cy); // contiguous Morton runs -> P processes
		return (int)((uint64_t)code * P / (1u<<(2*MBITS)));
	};
	auto owner_flowhash=[&](int i)->int{ uint64_t h=(uint64_t)i*0x9e3779b97f4a7c15ull; return (int)((h>>32)%P); };

	auto mean_box_fraction=[&](const std::function<int(int)>&own, std::vector<double>&px, std::vector<double>&py, bool force_hash)->double{
		// box per process = owned players' bounds grown by AOI_KEEP; return mean (box area / world area).
		std::vector<double> x0(P,1e30),y0(P,1e30),x1(P,-1e30),y1(P,-1e30); std::vector<int> cnt(P,0);
		for(int i=0;i<N;i++){ int p= force_hash? (int)(((uint64_t)i*0x9e3779b97f4a7c15ull>>32)%P) : own(i);
			x0[p]=std::min(x0[p],px[i]-AOI_KEEP); y0[p]=std::min(y0[p],py[i]-AOI_KEEP);
			x1[p]=std::max(x1[p],px[i]+AOI_KEEP); y1[p]=std::max(y1[p],py[i]+AOI_KEEP); cnt[p]++; }
		double sum=0; int np=0;
		for(int p=0;p<P;p++) if(cnt[p]>0){ double a=std::max(0.0,x1[p]-x0[p])*std::max(0.0,y1[p]-y0[p]); sum+=a/(WORLD*WORLD); np++; }
		return np? sum/np : 0;
	};
	// plant: territory assignment forced to use the id hash (ignores position) -> box stops shrinking.
	double terr = mean_box_fraction(owner_territory, px, py, plant);
	double flow = mean_box_fraction(owner_flowhash, px, py, false);

	if (plant) {
		if (terr > 0.5) { std::printf("control: plant caught (id-hash 'territory' box blew up to %.0f%% of world, no longer bounded)\n", 100*terr); return 0; }
		std::printf("FAIL: plant not caught (box %.2f)\n", terr); return 1;
	}
	if (terr < 0.25 && terr < flow*0.5) {
		std::printf("territory_assign: territory box %.1f%% of world vs flow-hash %.1f%% -- spatial assignment bounds the per-process working set; flow-hash does not\n",
		            100*terr, 100*flow);
		return 0;
	}
	std::printf("FAIL: territory box %.3f, flowhash box %.3f (territory not bounded)\n", terr, flow);
	return 1;
}
