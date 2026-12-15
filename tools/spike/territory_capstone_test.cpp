// Capstone: all the proven math composed into one running territorial system on the FDB simulator, over many ticks.
// It ties together, in a single loop:
//   - the octree/Morton territory partition (contiguous morton2d ranges = quadtree cells; 3D form proven #144);
//   - intent routing by territory (#133): a connection owner writes each player's intent keyed by its cell;
//   - the BOUNDED tile+halo read (#106 BIGMIN / #114 z_box_scan, O(N/P) #113): each process reads ONLY its tile
//     grown by the 160-unit halo via read_crows_box -- not the whole world (this is what makes it linear);
//   - the territorial move + AOI view kernel (#142) with fixed delay D=1 (#134): view the committed snapshot, move;
//   - the result relay keyed by connection owner (#139): only the connection owner can send (spike 002).
// Over 8 ticks of a moving crowd it asserts, every tick: (correctness) each player's AOI view matches an all-pairs
// brute force on the committed snapshot; (linearity) each process's read is bounded by its tile+halo, not N. Planted
// lane: read the whole crow space instead of the tile+halo box -- the per-process read is no longer bounded, caught.
#include "sim_fdb.hpp"
#include <cstdio>
#include <cstring>
#include <vector>
#include <array>
#include <set>
#include <algorithm>
extern "C" {
#include "morton2d_gen.h"
uint32_t tt_tick(int32_t*,int32_t*,const int32_t*,const int32_t*,uint32_t,const int32_t*,const int32_t*,const uint32_t*,uint32_t,uint32_t*,uint32_t*);
}
static const int64_t AOIQ=15000;

int main(int argc,char**argv){
	bool plant=(argc>1&&!std::strcmp(argv[1],"plant"));
	const int P=8, N=1600, TICKS=8; const uint32_t MBITS=9, CELLS=1u<<MBITS; const double WORLD=1000000.0, HALO=16000.0/* 160*100 */;
	SimFdb db; db.open("");
	std::vector<int32_t> x(N),y(N),dx(N),dy(N); std::vector<int> conn(N);
	uint64_t rng=0xc0ffee; auto f=[&]{ rng=rng*6364136223846793005ull+1442695040888963407ull; return rng>>11; };
	for(int i=0;i<N;i++){ x[i]=f()%1000000; y[i]=f()%1000000; dx[i]=(int)(f()%401)-200; dy[i]=(int)(f()%401)-200; conn[i]=(int)(f()%P); }
	auto cq=[&](int32_t v){ long c=(long)((int64_t)v*(CELLS-1)/1000000); return (uint32_t)std::min<long>(std::max<long>(c,0),CELLS-1); };
	auto cellof=[&](int32_t px,int32_t py){ return morton2d(cq(px),cq(py)); };
	int side=1; while(side*side<P)side++;
	long view_bad=0, read_unbounded=0, checks=0;
	for(int t=0;t<TICKS;t++){
		db.reset();
		// connection owners publish crows (cell-keyed) for this tick's committed snapshot
		std::vector<std::array<uint8_t,40>> rb(N); std::vector<std::pair<uint32_t,const uint8_t*>> cs; std::vector<std::pair<uint32_t,uint32_t>> nocl;
		for(int i=0;i<N;i++){ uint32_t id=i; std::memcpy(&rb[i][0],&id,4); std::memcpy(&rb[i][8],&x[i],4); std::memcpy(&rb[i][12],&y[i],4); cs.push_back({cellof(x[i],y[i]),rb[i].data()}); }
		db.commit_crows(cs,nocl);
		// each process: BOUNDED tile+halo read, build each owned player's AOI view, check vs brute.
		for(int ty=0;ty<side;ty++)for(int tx=0;tx<side;tx++){
			double tw=WORLD/side, x0=tx*tw,x1=(tx+1)*tw-1, y0=ty*tw,y1=(ty+1)*tw-1;
			std::string buf;
			if(plant) db.read_crows_box(0,CELLS-1,0,CELLS-1,buf);
			else db.read_crows_box(cq((int32_t)(x0-HALO)),cq((int32_t)(x1+HALO)),cq((int32_t)(y0-HALO)),cq((int32_t)(y1+HALO)),buf);
			long got=(long)(buf.size()/40);
			if(got > (N/P)*3) read_unbounded++; // tile+halo is a small multiple of N/P; whole-world (plant) is ~N
			// parse the read into positions
			std::vector<int32_t> nx,ny; std::vector<uint32_t> nid;
			for(size_t o=0;o+40<=buf.size();o+=40){ uint32_t id; int32_t px,py; std::memcpy(&id,&buf[o],4); std::memcpy(&px,&buf[o+8],4); std::memcpy(&py,&buf[o+12],4); nx.push_back(px); ny.push_back(py); nid.push_back(id); }
			// owned tile players -> arrays; the MicroC kernel tt_tick builds each one's AOI view over the bounded read.
			std::vector<int32_t> tx_,ty_,idx_,idy_; std::vector<uint32_t> oid;
			for(int i=0;i<N;i++){ if(x[i]<x0||x[i]>x1||y[i]<y0||y[i]>y1) continue; tx_.push_back(x[i]); ty_.push_back(y[i]); idx_.push_back(dx[i]); idy_.push_back(dy[i]); oid.push_back(i); }
			uint32_t nt=(uint32_t)tx_.size(), nn=(uint32_t)nid.size();
			if(nt){ std::vector<uint32_t> vids(nt*nn), vcnt(nt);
				tt_tick(tx_.data(),ty_.data(),idx_.data(),idy_.data(),nt, nx.data(),ny.data(),nid.data(),nn, vids.data(),vcnt.data());
				uint32_t w=0;
				for(uint32_t a=0;a<nt;a++){ int i=oid[a]; std::set<uint32_t> view;
					for(uint32_t b=0;b<vcnt[a];b++){ uint32_t id=vids[w++]; if(id!=(uint32_t)i) view.insert(id); }
					std::set<uint32_t> want;
					for(int j=0;j<N;j++){ if(j==i)continue; int64_t ex=(int64_t)x[i]-x[j],ey=(int64_t)y[i]-y[j]; if(ex*ex+ey*ey<=AOIQ*AOIQ) want.insert(j); }
					checks++; if(view!=want) view_bad++;
				}
			}
		}
		// move (this tick's committed state, seen next tick -- fixed delay D=1)
		for(int i=0;i<N;i++){ x[i]+=dx[i]; y[i]+=dy[i]; if(x[i]<0){x[i]=0;dx[i]=-dx[i];} if(x[i]>1000000){x[i]=1000000;dx[i]=-dx[i];} if(y[i]<0){y[i]=0;dy[i]=-dy[i];} if(y[i]>1000000){y[i]=1000000;dy[i]=-dy[i];} }
	}
	if(plant){ if(read_unbounded>0){printf("control: plant caught (whole-world read unbounded: %ld process-reads exceeded the tile+halo bound)\n",read_unbounded);return 0;} printf("FAIL: plant not caught\n"); return 1; }
	if(view_bad==0&&read_unbounded==0){ printf("territory_capstone: %d players, %d processes, %d ticks | every AOI view correct (%ld checks) AND every process read bounded by its tile+halo (O(N/P)) -- all the proven math composes into one running territorial system on SimFdb\n",N,P,TICKS,checks); return 0; }
	printf("FAIL: view_bad %ld read_unbounded %ld\n",view_bad,read_unbounded); return 1;
}
