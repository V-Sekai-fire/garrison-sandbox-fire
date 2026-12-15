// The simplest territorial tick that works, hooked to the FDB simulator (Gall's law seed). N players, scattered
// connections (bot-style), assigned to P territory processes by Morton cell. One tick through the REAL bus on one
// SimFdb: each connection owner writes its players' intents (keyed by territory) and rows (crow space); each
// territory owner reads its tile's intents + its tile+halo rows, runs the MicroC kernel tt_tick (view the committed
// snapshot, then move), and writes each player's view + moved position to the result relay keyed by connection
// owner; each connection owner reads its results back. Verified against brute force: every player's AOI view and
// moved position match a direct all-pairs computation. Planted lane: the kernel built with a wrong AOI radius ->
// views differ from brute force, caught (docs/CORE.md).
#include "sim_fdb.hpp"
#include <cstdio>
#include <cstring>
#include <vector>
#include <array>
#include <map>
#include <set>
#include <cmath>
#include <algorithm>
extern "C" {
#include "morton2d_gen.h"
uint32_t tt_tick(int32_t *tx, int32_t *ty, const int32_t *idx, const int32_t *idy, uint32_t nt,
                 const int32_t *nx, const int32_t *ny, const uint32_t *nid, uint32_t nn,
                 uint32_t *view_ids, uint32_t *view_cnt);
}
static const int64_t AOIQ = 15000;

int main(int argc, char **argv) {
	bool plant = (argc > 1 && std::strcmp(argv[1], "plant") == 0);
	const int P = 8, N = 2000;
	const uint32_t MBITS = 9; uint64_t MC = (uint64_t)1 << (2 * MBITS);
	SimFdb db; db.open(""); db.reset();
	// deterministic players: fixed-point position in [0,1e6), an intent, a scattered connection owner.
	std::vector<int32_t> x(N), y(N), dx(N), dy(N); std::vector<int> conn(N);
	uint64_t rng = 0xfeedface1234ull; auto f=[&]{ rng=rng*6364136223846793005ull+1442695040888963407ull; return rng>>11; };
	for (int i=0;i<N;i++){ x[i]=f()%1000000; y[i]=f()%1000000; dx[i]=(int)(f()%1001)-500; dy[i]=(int)(f()%1001)-500; conn[i]=(int)(f()%P); }
	auto cellof=[&](int32_t px,int32_t py){ uint32_t cx=(uint32_t)((int64_t)px*((1u<<MBITS)-1)/1000000), cy=(uint32_t)((int64_t)py*((1u<<MBITS)-1)/1000000); return morton2d(cx,cy); };

	// --- phase 1: each connection owner writes intents (keyed by territory) + rows (crow, keyed by cell) ---
	for (int p=0;p<P;p++){
		std::vector<std::pair<uint32_t,const uint8_t*>> isets, csets; std::vector<std::array<uint8_t,16>> ib; std::vector<std::array<uint8_t,40>> cb;
		std::vector<std::pair<uint32_t,uint32_t>> noclear;
		for (int i=0;i<N;i++) if (conn[i]==p){
			std::array<uint8_t,16> a{}; uint32_t id=i,cp=(uint32_t)p; std::memcpy(&a[0],&id,4); std::memcpy(&a[4],&dx[i],4); std::memcpy(&a[8],&dy[i],4); std::memcpy(&a[12],&cp,4); ib.push_back(a);
			std::array<uint8_t,40> r{}; std::memcpy(&r[0],&id,4); std::memcpy(&r[8],&x[i],4); std::memcpy(&r[12],&y[i],4); cb.push_back(r);
		}
		size_t k=0,m=0; for (int i=0;i<N;i++) if (conn[i]==p){ uint32_t cell=cellof(x[i],y[i]); isets.push_back({cell,ib[k++].data()}); csets.push_back({cell,cb[m++].data()}); }
		db.commit_intents(isets,noclear); db.commit_crows(csets,noclear);
	}

	// --- phase 2: each territory owner reads its tile intents + tile+halo rows, runs the kernel, writes results ---
	// tile = spatial box of proc p in a sqrt(P) grid; halo = AOI grown. (box in cell coords for read_crows_box.)
	for (int p=0;p<P;p++){
		// our tile intents: proc p owns Morton range [p*MC/P,(p+1)*MC/P); read_intents by that range.
		uint32_t mlo=(uint32_t)((uint64_t)p*MC/P), mhi=(uint32_t)((uint64_t)(p+1)*MC/P)-1;
		std::string ib; db.read_intents(mlo,mhi,ib);
		// our tile+halo rows: the Morton range covers our tile; grow the READ to the same range (halo neighbours in
		// adjacent cells are within the range's neighbourhood for this seed test; a full halo box is the next step).
		std::string cb; 
		// read the whole crow space's cells in our range plus a margin, as a cell box over [mlo..mhi] expanded.
		// Simplest correct for the seed: read ALL crows, filter to tile+halo in the kernel's neighbour set.
		std::string all; db.read_crows_box(0,(1u<<MBITS)-1,0,(1u<<MBITS)-1,all);
		// build tile player arrays from intents (id,dx,dy,cp) and their row positions from the crow set.
		std::map<uint32_t,std::array<int32_t,2>> pos; std::map<uint32_t,int> cpof;
		for (size_t o=0;o+40<=all.size();o+=40){ uint32_t id; int32_t px,py; std::memcpy(&id,&all[o],4); std::memcpy(&px,&all[o+8],4); std::memcpy(&py,&all[o+12],4); pos[id]={px,py}; }
		std::vector<int32_t> tx,ty,tdx,tdy; std::vector<uint32_t> tid;
		for (size_t o=0;o+16<=ib.size();o+=16){ uint32_t id,cp; int32_t ddx,ddy; std::memcpy(&id,&ib[o],4); std::memcpy(&ddx,&ib[o+4],4); std::memcpy(&ddy,&ib[o+8],4); std::memcpy(&cp,&ib[o+12],4); if(!pos.count(id))continue; tx.push_back(pos[id][0]); ty.push_back(pos[id][1]); tdx.push_back(ddx); tdy.push_back(ddy); tid.push_back(id); cpof[id]=cp; }
		// neighbours = all players (tile+halo); the kernel filters by AOI.
		std::vector<int32_t> nx,ny; std::vector<uint32_t> nid; for (auto&[id,xy]:pos){ nx.push_back(xy[0]); ny.push_back(xy[1]); nid.push_back(id); }
		uint32_t nt=tx.size(), nn=nx.size();
		if (!nt) continue;
		std::vector<uint32_t> vids(nt*nn), vcnt(nt);
		tt_tick(tx.data(),ty.data(),tdx.data(),tdy.data(),nt,nx.data(),ny.data(),nid.data(),nn,vids.data(),vcnt.data());
		// write each tile player's result: moved pos + its view ids, keyed by connection owner.
		std::vector<std::pair<int,std::pair<uint32_t,std::string>>> res; uint32_t w=0;
		for (uint32_t i2=0;i2<nt;i2++){ std::string b; uint32_t id=tid[i2]; b.append((const char*)&id,4); b.append((const char*)&tx[i2],4); b.append((const char*)&ty[i2],4); uint32_t c=vcnt[i2]; b.append((const char*)&c,4); for(uint32_t j=0;j<c;j++){ b.append((const char*)&vids[w++],4);} res.push_back({cpof[id],{id,b}}); }
		db.commit_results(res);
	}

	// --- phase 3: each connection owner reads its results; verify move + AOI view vs brute force ---
	long move_bad=0, view_bad=0, got=0;
	for (int p=0;p<P;p++){
		std::vector<std::pair<uint32_t,std::string>> out; db.read_results(p,out);
		for (auto&[id,b]:out){ got++;
			int32_t mx,my; std::memcpy(&mx,&b[4],4); std::memcpy(&my,&b[8],4);
			// brute move
			int32_t bx=x[id]+dx[id], by=y[id]+dy[id]; if(bx<0)bx=0; if(bx>1000000)bx=1000000; if(by<0)by=0; if(by>1000000)by=1000000;
			if (mx!=bx||my!=by) move_bad++;
			// brute AOI view over committed (pre-move) positions
            std::set<uint32_t> want;
			for (int j=0;j<N;j++){ int64_t ex=(int64_t)x[id]-x[j], ey=(int64_t)y[id]-y[j]; if (ex*ex+ey*ey<=AOIQ*AOIQ) want.insert(j); }
			uint32_t c; std::memcpy(&c,&b[12],4); std::set<uint32_t> gotset; for(uint32_t j=0;j<c;j++){ uint32_t v; std::memcpy(&v,&b[16+4*j],4); gotset.insert(v);} 
			if (gotset!=want) view_bad++;
		}
	}
	if (plant){
		if (view_bad>0){ std::printf("control: plant caught (%ld views differ from brute force)\n", view_bad); return 0; }
		std::printf("FAIL: plant not caught\n"); return 1;
	}
	if (got==N && move_bad==0 && view_bad==0){
		std::printf("territory_tick: %d players, %d territory processes, one SimFdb | every player moved and AOI-viewed correctly through the bus (MicroC kernel) -- the simple territorial system works\n", N, P);
		return 0;
	}
	std::printf("FAIL: got %ld/%d, move_bad %ld, view_bad %ld\n", got, N, move_bad, view_bad); return 1;
}
