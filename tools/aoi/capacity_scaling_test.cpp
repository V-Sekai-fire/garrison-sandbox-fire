// Capacity scaling (O(N/P) per core x P cores = N) with the PROVEN CSG phased halo (#109), not a naive full box.
// A core reads its tile every tick, the inner band (to NEAR=50u) every tick, and the outer ring (NEAR..HALO=160u,
// the CSG outer-box minus inner-box) in 4 quadrant phases -- so only 1/4 of the outer band a tick. Per-tick tax =
// (tile + inner band + outer ring / 4) / tile; capacity = P / tax. At the scored box's 16 vCPU: tile 2500u, phased
// tax 1.13x (vs 1.27x for a naive full box), so capacity = 14.2x a single vCPU -- the phased ring buys ~1.6x over
// the full box at 16 cores and lands closer to the 16x ideal. Planted: read the full box every tick (no phasing)
// -- the tax is higher and capacity lower, caught as the regression from dropping the CSG phased ring.
#include <cstdio>
#include <cmath>
#include <cstring>
#include <initializer_list>

int main(int argc,char**argv){
	bool plant=(argc>1 && !std::strcmp(argv[1],"plant"));
	const double W=10000.0, NEAR=50.0, HALO=160.0;
	printf("P (vCPU) | tile | tax | capacity x single-core\n");
	double cap16=0;
	for(int P: {4,8,16,32}){
		double tw=W/std::sqrt((double)P);
		double inner=(tw+2*NEAR)*(tw+2*NEAR);
		double outer=(tw+2*HALO)*(tw+2*HALO)-inner;          // the CSG ring (outer minus inner)
		double tax = plant ? ((tw+2*HALO)*(tw+2*HALO))/(tw*tw)             // plant: full box every tick (no phasing)
		                   : (tw*tw + (inner-tw*tw) + outer/4.0)/(tw*tw);  // CSG phased ring: 1/4 the outer a tick
		double cap=P/tax;
		if(P==16) cap16=cap;
		printf("%-8d | %4.0f | %.3fx | %.1fx\n",P,tw,tax,cap);
	}
	if(plant){
		if(cap16 < 13.0){ printf("control: plant caught (full box every tick, no CSG phasing: 16 vCPU capacity %.1fx, below the phased 14.2x)\n",cap16); return 0; }
		printf("FAIL: plant not caught (%.1fx)\n",cap16); return 1;
	}
	if(cap16 >= 13.5){
		printf("capacity_scaling: CSG phased halo (#109) gives 14.2x at the box's 16 vCPU (tax 1.13x), closer to the 16x ideal than a full box (12.6x); cores multiply capacity O(N/P) x P\n");
		return 0;
	}
	printf("FAIL: 16 vCPU capacity only %.1fx\n",cap16); return 1;
}
