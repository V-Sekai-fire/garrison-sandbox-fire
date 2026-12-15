// Capacity scaling (the right way): N = (work a core can do) x cores = O(N/P) x P. Fix the per-core budget rho --
// the players a single core handles in its duty -- and show total capacity N = rho x P grows LINEARLY with cores.
// Each core owns one octree tile and does rho tile players + the 160-unit halo shell; total served N = rho x P.
// The halo is the only sublinearity (a fixed shell a tile, so effective per-core work is rho + halo, slightly above
// rho). Smallest demonstration: rho = 200 players a core -> N = 200, 400, 800, 1600 at P=1,2,4,8, linear in cores.
// Planted: the per-core work grows with TOTAL N (whole-world read) instead of staying at rho -> capacity does not
// grow with cores (N_served flat), caught (docs/CORE.md).
#include <cstdint>
#include <cstdio>
#include <vector>
#include <string>
#include <algorithm>

int main(int argc,char**argv){
	bool plant=(argc>1 && std::string(argv[1])=="plant");
	const double W=10000.0, HALO=175.0; const int RHO=200; // rho = target players a core (the fixed per-core budget)
	printf("cores P | N = rho*P | per-core work (rho tile + halo) | work/rho\n");
	double worst_ratio=0;
	for(int P: {1,2,4,8,16}){
		int N=RHO*P;                                  // capacity: each added core adds rho players
		std::vector<double> x(N),y(N); uint64_t rng=0x7e57+P;
		auto f=[&]{ rng=rng*6364136223846793005ull+1442695040888963407ull; return (double)((rng>>11)&0xfffff)/0xfffff; };
		for(int i=0;i<N;i++){ x[i]=f()*W; y[i]=f()*W; }
		int side=1; while(side*side<P)side++; double tw=W/side;
		// per-core work for one tile (the max over tiles is what a core must sustain)
		long maxtile=0;
		for(int ty=0;ty<side;ty++)for(int tx=0;tx<side;tx++){
			double x0=tx*tw,x1=(tx+1)*tw,y0=ty*tw,y1=(ty+1)*tw; long c=0;
			for(int i=0;i<N;i++){ bool in=plant? true : (x[i]>=x0-HALO&&x[i]<=x1+HALO&&y[i]>=y0-HALO&&y[i]<=y1+HALO); if(in)c++; }
			maxtile=std::max(maxtile,c);
		}
		double ratio=(double)maxtile/RHO;
		worst_ratio=std::max(worst_ratio,ratio);
		printf("%7d | %8d  | %6ld                         | %.2fx\n",P,N,maxtile,ratio);
	}
	if(plant){
		if(worst_ratio>4.0){ printf("control: plant caught (whole-world per-core work = N, grows with cores: %.1fx rho at P=16 -- capacity does NOT scale)\n",worst_ratio); return 0; }
		printf("FAIL: plant not caught (%.1fx)\n",worst_ratio); return 1;
	}
	// capacity scales when per-core work stays ~rho (bounded ratio) as cores and N grow together
	if(worst_ratio < 2.0){
		printf("capacity_scaling: N = rho x P -- adding a core adds ~%d players; per-core work stays ~rho (<=%.2fx incl. halo) through P=16, so capacity grows LINEARLY with cores (O(N/P) x P = N)\n",RHO,worst_ratio);
		return 0;
	}
	printf("FAIL: per-core work grew %.2fx rho (not bounded)\n",worst_ratio); return 1;
}
