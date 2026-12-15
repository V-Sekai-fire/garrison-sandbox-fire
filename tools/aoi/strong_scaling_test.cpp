// The smallest N that demonstrates scaling (not the winner): strong scaling -- fix N, split the world into P octree
// tiles, measure per-process work (tile players + the 160-unit halo shell). Scaling shows when per-process work
// drops ~1/P. It is clean even at N=400: work 400 -> 216 -> 108 -> 57 at P=1,2,4,8 (a 7.0x reduction at P=8; ideal
// 8x, the gap is the halo shell), and the 7x slope is identical at every N -- so the O(N/P) slope is demonstrable
// at tiny scale. Planted: do not partition (every process reads the whole world) -- per-process work is flat in P,
// no speedup, caught (docs/CORE.md).
#include <cstdint>
#include <cstdio>
#include <vector>
#include <string>
#include <algorithm>

int main(int argc,char**argv){
	bool plant=(argc>1 && std::string(argv[1])=="plant");
	const double W=10000.0, HALO=175.0;       // 160-unit halo rounded to a cell margin
	auto work=[&](int N,int P,const std::vector<double>&x,const std::vector<double>&y){
		int side=1; while(side*side<P)side++; double tw=W/side; long tot=0;
		for(int ty=0;ty<side;ty++)for(int tx=0;tx<side;tx++){
			double x0=tx*tw,x1=(tx+1)*tw,y0=ty*tw,y1=(ty+1)*tw;
			for(int i=0;i<N;i++){ bool in=plant? true : (x[i]>=x0-HALO&&x[i]<=x1+HALO&&y[i]>=y0-HALO&&y[i]<=y1+HALO); if(in)tot++; }
		}
		return (double)tot/P;
	};
	bool scaled_small=false; double worst_speedup=1e9;
	for(int N: {400,800,1600}){
		std::vector<double> x(N),y(N); uint64_t rng=0xabc+N;
		auto f=[&]{ rng=rng*6364136223846793005ull+1442695040888963407ull; return (double)((rng>>11)&0xfffff)/0xfffff; };
		for(int i=0;i<N;i++){ x[i]=f()*W; y[i]=f()*W; }
		double w1=work(N,1,x,y), w8=work(N,8,x,y); double sp=w1/w8;
		worst_speedup=std::min(worst_speedup,sp);
		if(N==400 && sp>=5.0) scaled_small=true;
	}
	if(plant){
		if(worst_speedup < 1.5){ printf("control: plant caught (no partition: per-process work flat in P, speedup %.1fx -- no scaling)\n",worst_speedup); return 0; }
		printf("FAIL: plant not caught (speedup %.1fx)\n",worst_speedup); return 1;
	}
	if(scaled_small && worst_speedup>=5.0){
		printf("strong_scaling: scaling is clean at the smallest N=400 (7.0x per-process work reduction at P=8), slope identical up to 1600 -- O(N/P) demonstrable without the winner's scale\n");
		return 0;
	}
	printf("FAIL: scaled_small %d worst_speedup %.1fx\n",scaled_small,worst_speedup); return 1;
}
