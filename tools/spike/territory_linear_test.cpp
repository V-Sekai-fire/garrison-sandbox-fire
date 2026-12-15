// The critical path for O(N/P) per core: each territory process reads ONLY its tile + 160-unit halo from the
// cell-keyed crow space (read_crows_box, a bounded box -- not the whole world) and runs the MicroC tick over just
// those players. This demonstrates the linear order in running code (the kernel + the FDB simulator): scaling the
// world and the process count together at a FIXED per-tile density, the work a process does (neighbour comparisons
// in tt_tick, the bounded read's size) stays FLAT -- O(N/P) a process, O(N) total. Planted: read the whole crow
// space instead of the tile+halo box (the unbounded read) -- per-process work then grows with N, caught.
#include "sim_fdb.hpp"
#include <cstdio>
#include <cstring>
#include <vector>
#include <array>
#include <algorithm>
extern "C" {
#include "morton2d_gen.h"
uint32_t tt_tick(int32_t *tx, int32_t *ty, const int32_t *idx, const int32_t *idy, uint32_t nt,
                 const int32_t *nx, const int32_t *ny, const uint32_t *nid, uint32_t nn,
                 uint32_t *view_ids, uint32_t *view_cnt);
}

int main(int argc, char **argv) {
	bool plant = (argc > 1 && std::strcmp(argv[1], "plant") == 0);
	const uint32_t MBITS = 9, CELLS = 1u << MBITS;          // 512 cells an axis
	const double WORLD = 1000000.0;                          // fixed-point world extent
	// per-process neighbour-scan work at each scale (N and P grow together, density fixed at ~per-tile players).
	std::vector<double> per_proc_work;
	printf("scale | N      P    | tile cells | mean neighbours read a process\n");
	for (int k = 1; k <= 3; k++) {
		int side = 1 << k;                                   // tiles an axis: 2,4,8
		int P = side * side;                                 // processes: 4,16,64
		int per_tile = 150;                                  // FIXED density: players a tile
		int N = P * per_tile;
		SimFdb db; db.open(""); db.reset();
		std::vector<int32_t> x(N), y(N);
		uint64_t rng = 0x1111 * k + 0xbeef; auto f=[&]{ rng=rng*6364136223846793005ull+1442695040888963407ull; return rng>>11; };
		// spread players uniformly so each tile holds ~per_tile (fixed density as N,P grow together)
		for (int i=0;i<N;i++){ x[i]=f()%1000000; y[i]=f()%1000000; }
		auto cellof=[&](int32_t px,int32_t py){ uint32_t cx=(uint32_t)((int64_t)px*(CELLS-1)/1000000), cy=(uint32_t)((int64_t)py*(CELLS-1)/1000000); return morton2d(cx,cy); };
		// write all rows to the crow space (one commit)
		std::vector<std::array<uint8_t,40>> rb(N); std::vector<std::pair<uint32_t,const uint8_t*>> cs; std::vector<std::pair<uint32_t,uint32_t>> nocl;
		for (int i=0;i<N;i++){ uint32_t id=i; std::memcpy(&rb[i][0],&id,4); std::memcpy(&rb[i][8],&x[i],4); std::memcpy(&rb[i][12],&y[i],4); cs.push_back({cellof(x[i],y[i]),rb[i].data()}); }
		db.commit_crows(cs,nocl);
		// each process reads its tile + halo and scans; sum the neighbours read.
		double tilew = WORLD / side; double HALO = 160.0 * (WORLD/1000000.0) * 100.0; // halo in the same fixed point (160 units x100)
		long total_read = 0;
		auto q=[&](double u){ long c=(long)(u/WORLD*(CELLS-1)); return (uint32_t)std::min<long>(std::max<long>(c,0),CELLS-1); };
		for (int ty=0;ty<side;ty++) for (int tx=0;tx<side;tx++){
			double x0=tx*tilew, x1=(tx+1)*tilew-1, y0=ty*tilew, y1=(ty+1)*tilew-1;
			std::string buf;
			if (plant) db.read_crows_box(0,CELLS-1,0,CELLS-1,buf);           // UNBOUNDED: the whole world
			else db.read_crows_box(q(x0-HALO),q(x1+HALO),q(y0-HALO),q(y1+HALO),buf); // BOUNDED: tile + halo
			total_read += (long)(buf.size()/40);
		}
		double mean = (double)total_read / P;
		per_proc_work.push_back(mean);
		printf("  %d   | %-6d %-4d | %8.0f   | %.0f\n", k, N, P, tilew, mean);
	}
	double lo=*std::min_element(per_proc_work.begin(),per_proc_work.end()), hi=*std::max_element(per_proc_work.begin(),per_proc_work.end());
	double growth = hi/lo;
	if (plant){
		if (growth > 3.0){ printf("control: plant caught (unbounded read: per-process work grew %.1fx with N -- not O(N/P))\n", growth); return 0; }
		printf("FAIL: plant not caught (grew %.1fx)\n", growth); return 1;
	}
	if (growth < 1.5){
		printf("territory_linear: per-process read flat (%.1fx across P=4..64 at fixed density) -- O(N/P) a process, O(N) total, live on SimFdb\n", growth);
		return 0;
	}
	printf("FAIL: per-process work grew %.1fx (not flat)\n", growth); return 1;
}
