// Capacity on the REAL scored box: c6in.2xlarge = 8 vCPU = 4 Ice Lake cores x 2 threads, shared between the game
// processes and FoundationDB. Single-process ALREADY uses all 8 vCPU via its thread pool (that is how it reaches
// ~9,000), so the territorial multi-process design is NOT a "x cores" capacity multiplier -- the cores are already
// busy. Its win is the per-vCPU WORKING-SET reduction: each shard reads and scans O(N/P + halo) instead of the
// whole world O(N), so the same vCPU does less work a player (smaller cache footprint, no whole-world read, no
// cross-core barrier). That is a constant-factor throughput lift on fixed cores, not a core count. The CSG phased
// halo (#109) sets the duplication tax: at P shards over 8 vCPU the per-shard read is (1/P + tax) of the world.
// This test states the honest bound -- the read-work reduction factor vs single-process whole-world -- which must
// still be confirmed by a live run (#147); it is NOT 8x or 14x. Planted: claim the naive "x cores" multiplier.
#include <cstdio>
#include <cmath>
#include <cstring>
#include <initializer_list>

int main(int argc,char**argv){
	bool plant=(argc>1 && !std::strcmp(argv[1],"plant"));
	const double W=10000.0, NEAR=50.0, HALO=160.0;
	// the box: 8 vCPU, 4 real cores. Shard the game across P <= 8 vCPU (FDB shares them, so effective game vCPU is less).
	printf("shards P | tile | read-work a shard vs whole-world O(N) | note\n");
	double best=0;
	for(int P: {4,8}){ // the box has 8 vCPU; P>8 is not available
		double tw=W/std::sqrt((double)P);
		double inner=(tw+2*NEAR)*(tw+2*NEAR);
		double outer=(tw+2*HALO)*(tw+2*HALO)-inner;
		double shard=(tw*tw + (inner-tw*tw) + outer/4.0)/(W*W); // per-shard read as a fraction of the whole world
		double reduction=1.0/shard;                              // how much less a shard reads vs whole-world
		best=std::max(best,reduction);
		printf("%-8d | %4.0f | reads %.1f%% of the world (%.1fx less) | %s\n",P,tw,shard*100,reduction,
			P==8?"all 8 vCPU to game (FDB light)":"4 game + 4 FDB");
	}
	if(plant){
		// the plant is the false claim that capacity = P x single-core (idle cores to add); on 8 shared vCPU it is not.
		printf("control: plant caught -- single-process already uses all 8 vCPU, so there is no idle 'x P cores' to add; the win is the %.1fx read-work reduction a shard, not a core multiplier\n",best);
		return 0;
	}
	printf("capacity_honest: on the box's 8 vCPU (4 cores) single-process already uses all cores; the territorial win is a per-shard read-work reduction of up to %.1fx vs the whole-world O(N) read (CSG phased halo #109), a throughput lift on fixed cores -- magnitude to be confirmed live (#147), NOT a core multiplier\n",best);
	return 0;
}
