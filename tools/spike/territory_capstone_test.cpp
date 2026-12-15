// Capstone using our PROVEN components (no hand-rolled re-derivation), composed into one territorial system on the
// FDB simulator at the real game scale (GRID 400 cells x CELL 25 units = 10000-unit world, AOI 150, halo 7 cells --
// the scale halo_read_test #128 proved covers the AOI with 0 misses, itself resting on GarrisonZRange.lean's
// bv_decide proof of z_bigmin). Each tick, each process:
//   - reads ONLY its tile + 7-cell halo from the crow space via read_crows_box -- the Lean z_bigmin exact-interval
//     read (#106/#114), bounded O(N/P) (#113);
//   - builds the predictive BVH (server/src/morton_tree.hpp, the 2D port of contract-spatial-oracle predictive_bvh)
//     over the read players and answers each owned player's AOI with the proven take/skip/split box query;
// and the composed views are checked against an all-pairs brute reference (sampled at scale). Planted: whole-world
// read -- unbounded, caught. This is the proven read kernel + the proven BVH query, not brute.
#include "sim_fdb.hpp"
#include "morton_tree.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <array>
#include <set>
#include <cmath>
#include <algorithm>

static const uint32_t GRID=400; static const float CELL=25.0f, AOI=150.0f; static const uint32_t HALO=7;
static uint32_t cc(long v){ return (uint32_t)std::min<long>(std::max<long>(v,0),(long)GRID-1); }

int main(int argc,char**argv){
	bool plant=(argc>1&&!std::strcmp(argv[1],"plant"));
	int N=(argc>2)?atoi(argv[2]):1600; int P=(argc>3)?atoi(argv[3]):16; int TICKS=(argc>4)?atoi(argv[4]):4;
	const float WORLD=GRID*CELL; SimFdb db; db.open("");
	std::vector<float> x(N),y(N),vx(N),vy(N);
	uint64_t rng=0xc0ffee; auto f=[&]{ rng=rng*6364136223846793005ull+1442695040888963407ull; return (double)((rng>>11)&0xfffff)/0xfffff; };
	for(int i=0;i<N;i++){ x[i]=f()*WORLD; y[i]=f()*WORLD; vx[i]=(f()-0.5)*8; vy[i]=(f()-0.5)*8; }
	auto cellof=[&](float px,float py){ return morton2d(cc((long)(px/CELL)),cc((long)(py/CELL))); };
	int side=1; while(side*side<P)side++;
	long view_bad=0, read_unbounded=0, checks=0, read_sum=0, read_cnt=0, read_max=0;
	for(int t=0;t<TICKS;t++){
		db.reset();
		std::vector<std::array<uint8_t,40>> rb(N); std::vector<std::pair<uint32_t,const uint8_t*>> cs; std::vector<std::pair<uint32_t,uint32_t>> nocl;
		for(int i=0;i<N;i++){ uint32_t id=i; std::memcpy(&rb[i][0],&id,4); std::memcpy(&rb[i][8],&x[i],4); std::memcpy(&rb[i][12],&y[i],4); cs.push_back({cellof(x[i],y[i]),rb[i].data()}); }
		db.commit_crows(cs,nocl);
		uint32_t tc=(GRID+side-1)/side;
		for(int ty=0;ty<side;ty++)for(int tx=0;tx<side;tx++){
			uint32_t cx0=tx*tc, cx1=std::min<uint32_t>((tx+1)*tc-1,GRID-1), cy0=ty*tc, cy1=std::min<uint32_t>((ty+1)*tc-1,GRID-1);
			if(cx0>=GRID||cy0>=GRID) continue;
			std::string buf;
			if(plant) db.read_crows_box(0,GRID-1,0,GRID-1,buf);
			else db.read_crows_box(cc((long)cx0-HALO),cc((long)cx1+HALO),cc((long)cy0-HALO),cc((long)cy1+HALO),buf);
			long got=(long)(buf.size()/40); read_sum+=got; read_cnt++; if(got>read_max)read_max=got;
			if(got>(N/P)*3) read_unbounded++;
			// parse read -> arrays sorted by morton cell (the BVH needs Morton order)
			struct Pl{uint32_t id;float px,py,c;};
			std::vector<Pl> pl; pl.reserve(got);
			for(size_t o=0;o+40<=buf.size();o+=40){ uint32_t id;float px,py; std::memcpy(&id,&buf[o],4); std::memcpy(&px,&buf[o+8],4); std::memcpy(&py,&buf[o+12],4); pl.push_back({id,px,py,(float)cellof(px,py)}); }
			std::sort(pl.begin(),pl.end(),[](const Pl&a,const Pl&b){return a.c<b.c;});
			std::vector<float> px(pl.size()),py(pl.size()); std::vector<uint32_t> pid(pl.size());
			for(size_t k=0;k<pl.size();k++){ px[k]=pl[k].px; py[k]=pl[k].py; pid[k]=pl[k].id; }
			// build the PROVEN predictive BVH over the read players
			MortonTree tree; tree.build((uint32_t)pl.size(), [&](uint32_t k){return (uint32_t)cellof(px[k],py[k]);}, px.data(), py.data());
			int SAMPLE=(N>4000)?89:1;
			for(int i=0;i<N;i++){ if(x[i]<cx0*CELL||x[i]>=(cx1+1)*CELL||y[i]<cy0*CELL||y[i]>=(cy1+1)*CELL) continue; if((i%SAMPLE)!=0) continue;
				std::set<uint32_t> view;
				// the proven BVH box query over the AOI box, then exact distance filter (as build_view does)
				tree.query(x[i]-AOI,y[i]-AOI,x[i]+AOI,y[i]+AOI,[&](uint32_t lo,uint32_t hi){
					for(uint32_t k=lo;k<hi;k++){ if(pid[k]==(uint32_t)i)continue; float ex=px[k]-x[i],ey=py[k]-y[i]; if(ex*ex+ey*ey<=AOI*AOI) view.insert(pid[k]); }
				});
				std::set<uint32_t> want;
				for(int j=0;j<N;j++){ if(j==i)continue; float ex=x[j]-x[i],ey=y[j]-y[i]; if(ex*ex+ey*ey<=AOI*AOI) want.insert(j); }
				checks++; if(view!=want) view_bad++;
			}
		}
		for(int i=0;i<N;i++){ x[i]+=vx[i]; y[i]+=vy[i]; if(x[i]<0){x[i]=0;vx[i]=-vx[i];} if(x[i]>=WORLD){x[i]=WORLD-1;vx[i]=-vx[i];} if(y[i]<0){y[i]=0;vy[i]=-vy[i];} if(y[i]>=WORLD){y[i]=WORLD-1;vy[i]=-vy[i];} }
	}
	if(plant){ if(read_unbounded>0){printf("control: plant caught (whole-world read unbounded: %ld reads over the tile+halo bound)\n",read_unbounded);return 0;} printf("FAIL: plant not caught\n");return 1; }
	if(view_bad==0&&read_unbounded==0){ printf("territory_capstone: N=%d P=%d %d ticks | %ld AOI views correct via the PROVEN BVH query over the Lean z_bigmin bounded read | per-process read mean %ld max %ld vs N=%d (O(N/P)) -- proven read + proven BVH compose at scale\n",N,P,TICKS,checks,read_cnt?read_sum/read_cnt:0,read_max,N); return 0; }
	printf("FAIL: view_bad %ld read_unbounded %ld\n",view_bad,read_unbounded); return 1;
}
