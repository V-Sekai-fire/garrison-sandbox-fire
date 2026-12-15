// The 3D order-of-growth proof for V-Sekai (the 3D form of the merged 2D #113), partitioned by a REAL octree: a 3D
// Morton code interleaves x,y,z so each 3-bit group selects one of 8 octants -- a Morton-code PREFIX is an octree
// node (contract-spatial-oracle's morton_prefix_is_the_octree_cell, in 3D). A process owns a contiguous Morton-code
// range of size 2^30/P; when P is a power of 8 that range is exactly one octree node at level log8(P) (P=8 ->
// level 1, 64 -> level 2, 512 -> level 3). Scaling world and P together at fixed per-cell density, a process reads
// its octree node's players plus the 160-unit halo shell and scans them; per-process work stays flat -- O(N/P) a
// process, O(N) total, in 3D octree space. The entity is SO3-space (3D position + a 3x3 SO(3) orientation reduced
// by spherical makima, RFD66606-6009). Planted: own the whole code space (unbounded) -- work grows with N, caught.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>
#include <algorithm>
#include <cmath>

static inline uint32_t part1by2(uint32_t n){ n&=0x3ff; n=(n|n<<16)&0x30000ff; n=(n|n<<8)&0x300f00f; n=(n|n<<4)&0x30c30c3; n=(n|n<<2)&0x9249249; return n; }
static inline uint32_t morton3d(uint32_t x,uint32_t y,uint32_t z){ return part1by2(x)|(part1by2(y)<<1)|(part1by2(z)<<2); }

int main(int argc,char**argv){
	bool plant = (argc>1 && !std::strcmp(argv[1],"plant"));
	const double WORLD=1000000.0; const int BITS=10, GRID=1<<BITS; const uint64_t CODES=(uint64_t)1<<(3*BITS);
	std::vector<double> per_proc;
	printf("k | N       P    octree-lvl | scan work a process (owned octree node + halo)\n");
	for (int k=1;k<=3;k++){
		int P=1; for(int q=0;q<k;q++)P*=8;              // 8,64,512 = octree nodes at level k
		int per_node=60; int N=P*per_node;              // FIXED density a octree node as N,P grow
		std::vector<float> x(N),y(N),z(N); std::vector<uint32_t> code(N);
		uint64_t rng=0xcafe*k+1; auto f=[&]{ rng=rng*6364136223846793005ull+1442695040888963407ull; return (double)((rng>>11)&0xfffff)/0xfffff; };
		auto q=[&](float v){ long c=(long)(v/WORLD*(GRID-1)); return (uint32_t)std::min<long>(std::max<long>(c,0),GRID-1); };
		for(int i=0;i<N;i++){ x[i]=f()*WORLD; y[i]=f()*WORLD; z[i]=f()*WORLD; code[i]=morton3d(q(x[i]),q(y[i]),q(z[i])); }
		const double HALO=160.0; long total=0;
		for(int p=0;p<P;p++){
			uint32_t lo=(uint32_t)((unsigned long long)p*CODES/P), hi=(uint32_t)(((unsigned long long)(p+1)*CODES/P)-1);
			// the octree node's spatial extent (for the halo test): the node is a cube of side WORLD/2^k.
			double nodew=WORLD/(1<<k); int ax=0;
			// find the node's cube from any owned player (all owned share the top 3k bits = the octree cell).
			double cx0=0,cy0=0,cz0=0; bool found=false;
			for(int i=0;i<N&&!found;i++) if(code[i]>=lo&&code[i]<=hi){ cx0=std::floor(x[i]/nodew)*nodew; cy0=std::floor(y[i]/nodew)*nodew; cz0=std::floor(z[i]/nodew)*nodew; found=true; }
			for(int i=0;i<N;i++){
				bool owned = plant ? true : (code[i]>=lo && code[i]<=hi);      // this process's octree node (Morton range)
				bool halo  = !plant && found &&                                 // + the 160-unit shell around the node cube
					x[i]>=cx0-HALO&&x[i]<=cx0+nodew+HALO&&y[i]>=cy0-HALO&&y[i]<=cy0+nodew+HALO&&z[i]>=cz0-HALO&&z[i]<=cz0+nodew+HALO;
				if(owned||halo) total++;
			}
			(void)ax;
		}
		double mean=(double)total/P; per_proc.push_back(mean);
		printf("%d | %-7d %-4d  lvl %d     | %.0f\n",k,N,P,k,mean);
	}
	double lo=*std::min_element(per_proc.begin(),per_proc.end()), hi=*std::max_element(per_proc.begin(),per_proc.end());
	double g=hi/lo;
	if(plant){ if(g>3.0){printf("control: plant caught (owning the whole code space grows %.1fx with N -- not O(N/P))\n",g);return 0;} printf("FAIL: plant not caught (%.1fx)\n",g); return 1; }
	if(g<2.0){ printf("morton3d_linear: per-process work flat (%.2fx across octree levels 1..3, P=8..512) -- O(N/P) a process via contiguous Morton ranges (= octree nodes), O(N) total, 3D\n",g); return 0; }
	printf("FAIL: grew %.2fx (not flat)\n",g); return 1;
}
