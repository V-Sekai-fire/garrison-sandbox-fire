// Gall's-law evolution of the territorial tick: the AOI view with hysteresis + enter/leave (docs/CORE.md -- a
// neighbour enters at 150 units and is kept out to 155, so enters and leaves do not flicker at the boundary).
// Two ticks over a moving crowd: tick 0 establishes each viewer's visible set; players move; tick 1 recomputes
// with hysteresis from the previous set, and the enters/leaves are checked against a brute-force reference that
// applies the same keep rule. No FDB here (the bus round trip is proven in territory_tick_test); this isolates the
// view kernel's hysteresis. Planted: the kernel built with no keep margin (KEEP_Q == AOI_Q) flickers at the
// boundary, so a kept-but-outside-150 neighbour is dropped and the enter/leave sets diverge -- caught.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>
#include <set>
#include <algorithm>
extern "C" {
uint32_t tt_view_hyst(int32_t ax, int32_t ay, const int32_t *nx, const int32_t *ny, const uint32_t *nid,
                      const uint8_t *prev, uint32_t nn, uint32_t *vis, uint8_t *is_new);
}
static const int64_t AOIQ = 15000, KEEPQ = 15500;

int main(int argc, char **argv) {
	bool plant = (argc > 1 && std::strcmp(argv[1], "plant") == 0);
	const int N = 1200;
	std::vector<int32_t> x(N), y(N), dx(N), dy(N);
	uint64_t rng = 0xa5a5c0ffeeull; auto f=[&]{ rng=rng*6364136223846793005ull+1442695040888963407ull; return rng>>11; };
	// a crowd clustered so many pairs sit near the 150-155 boundary (where hysteresis matters)
	for (int i=0;i<N;i++){ x[i]=500000+(int)(f()%40000)-20000; y[i]=500000+(int)(f()%40000)-20000; dx[i]=(int)(f()%601)-300; dy[i]=(int)(f()%601)-300; }
	// neighbour arrays (all players; a viewer skips itself via id)
	std::vector<int32_t> nx(N),ny(N); std::vector<uint32_t> nid(N);
	// per-viewer previous-visible flags over the neighbour array
	std::vector<std::vector<uint8_t>> prev(N, std::vector<uint8_t>(N,0));
	long enter_bad=0, set_bad=0, checks=0;
	int64_t keepq = plant ? AOIQ : KEEPQ; // plant: the kernel's KEEP==AOI (no hysteresis); brute uses real KEEP always
	(void)keepq;
	for (int t=0;t<2;t++){
		for (int i=0;i<N;i++){ nx[i]=x[i]; ny[i]=y[i]; nid[i]=i; }
		std::vector<std::set<uint32_t>> now(N);
		for (int v=0; v<N; v++){
			std::vector<uint32_t> vis(N); std::vector<uint8_t> isnew(N);
			uint32_t c = tt_view_hyst(x[v],y[v],nx.data(),ny.data(),nid.data(),prev[v].data(),(uint32_t)N,vis.data(),isnew.data());
			// brute-force reference for this viewer: enter at 150, keep to 155 if prev-visible (real rule).
            std::set<uint32_t> want; std::set<uint32_t> wenter;
			for (int j=0;j<N;j++){ if(j==v)continue; int64_t ex=(int64_t)x[v]-x[j], ey=(int64_t)y[v]-y[j]; int64_t d2=ex*ex+ey*ey;
				bool in=d2<=AOIQ*AOIQ, kept=prev[v][j]&&d2<=KEEPQ*KEEPQ;
				if(in||kept){ want.insert(j); if(in&&!prev[v][j]) wenter.insert(j); } }
			std::set<uint32_t> got, genter; for(uint32_t k=0;k<c;k++){ if(vis[k]==(uint32_t)v)continue; got.insert(vis[k]); if(isnew[k]) genter.insert(vis[k]); }
			if (t==1){ checks++; if(got!=want) set_bad++; if(genter!=wenter) enter_bad++; }
			now[v]=got;
		}
		// move, then set prev = now (next tick's hysteresis base)
		for (int i=0;i<N;i++){ x[i]+=dx[i]; y[i]+=dy[i]; }
		for (int v=0; v<N; v++){ for (int j=0;j<N;j++) prev[v][j]=now[v].count(j)?1:0; }
	}
	if (plant){
		if (set_bad>0||enter_bad>0){ std::printf("control: plant caught (no-hysteresis kernel: %ld view sets, %ld enter sets diverge)\n", set_bad, enter_bad); return 0; }
		std::printf("FAIL: plant not caught\n"); return 1;
	}
	if (set_bad==0 && enter_bad==0){
		std::printf("territory_hyst: %d players, 2 ticks | AOI view with 150/155 hysteresis and enters match brute force over %ld viewer-checks -- the view protocol grows correctly\n", N, checks);
		return 0;
	}
	std::printf("FAIL: set_bad %ld enter_bad %ld\n", set_bad, enter_bad); return 1;
}
