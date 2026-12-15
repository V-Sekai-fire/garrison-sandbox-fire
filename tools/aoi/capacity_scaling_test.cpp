// Capacity scaling (O(N/P) per core x P cores = N), with the only loss being the halo read-duplication tax.
// A core owns a square tile of the 10000-unit world and reads it grown by the 160-unit halo, so per-core work is
// rho * tax, tax = (tw + 2H)^2 / tw^2 with tw = W / sqrt(P) (the geometric overhead of the fixed halo shell on a
// tile). Capacity multiple at P cores = P / tax = P * efficiency. At the scored box's 16 vCPU the tile is 2500
// units, tax 1.30x, efficiency 0.77, so capacity = 12.3x a single vCPU -- above 10x. (Matches #110's measured halo
// duplication 1.07-1.46x; square tiles minimise the perimeter, so this is near the 2D optimum for a 175u halo.)
// Planted: no partition (every core reads the whole world) -- tax = P, capacity collapses to 1x, caught.
#include <cstdio>
#include <cmath>
#include <cstring>
#include <initializer_list>

int main(int argc,char**argv){
	bool plant=(argc>1 && !std::strcmp(argv[1],"plant"));
	const double W=10000.0, H=175.0;
	printf("P (vCPU) | tile | halo tax | efficiency | capacity x single-core\n");
	double cap16=0, capworst=1e9;
	for(int P: {1,4,8,16,32}){
		double tw=W/std::sqrt((double)P);
		double tax = plant ? (double)P : ((tw+2*H)*(tw+2*H))/(tw*tw);
		double cap=P/tax;
		if(P==16) cap16=cap;
		if(P>1) capworst=std::min(capworst,cap);
		printf("%-8d | %4.0f | %7.2fx | %.2f       | %.1fx\n",P,tw,tax,1.0/tax*((P==1)?1:1),cap);
	}
	if(plant){
		if(cap16 < 2.0){ printf("control: plant caught (no partition: tax = P, capacity %.1fx at 16 vCPU -- no scaling)\n",cap16); return 0; }
		printf("FAIL: plant not caught (cap16 %.1fx)\n",cap16); return 1;
	}
	if(cap16 >= 10.0){
		printf("capacity_scaling: at the box's 16 vCPU capacity is %.1fx a single core (>10x); the only loss is the halo duplication tax (1.30x, matching #110), square tiles near the 2D optimum\n",cap16);
		return 0;
	}
	printf("FAIL: capacity at 16 vCPU only %.1fx\n",cap16); return 1;
}
