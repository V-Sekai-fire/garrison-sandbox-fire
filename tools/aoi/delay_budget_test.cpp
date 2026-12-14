// The gating number for the N-dual-role lockstep: does a fixed input delay of D=1 tick keep the MOVE/USE ack inside
// the gate (p95 < 100 ms, p99 < 150 ms, docs/challenge-inventory.md)? Deterministic accounting over a tick's worth
// of arrival phases. The pipeline for a cross-territory intent (Age of Empires fixed-delay lockstep):
//   t_arrive (uniform in a 50 ms tick) -> the transport writes it to FDB (hop ~2.5 ms) -> it is SCHEDULED for the
//   sim's tick T+D, so it waits to the next sim-tick boundary plus (D-1) whole ticks -> the territory sim runs
//   (within the 50 ms tick) -> writes the row -> the transport reads it (hop ~2.5 ms) and sends on its next send.
// The irreducible cost is the phase wait to the scheduled tick plus the two colocated FDB hops. Note D=1 == the
// current single-process behaviour (apply at the next tick boundary), now deterministic/agreed across processes --
// so D=1 adds only the ~5 ms of hops over today's latency, not a whole extra tick; D=2 adds a real extra tick. Measured inputs: TICK 50 ms, HOP 2.5 ms (every ramp
// measured fdb ~3 ms), send jitter up to 1 ms. Proves D=1 fits and (plant) D=2 busts p99.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>
#include <algorithm>
#include <cmath>

int main(int argc, char **argv) {
	bool plant = (argc > 1 && std::strcmp(argv[1], "plant") == 0);
	const double TICK = 50.0, HOP = 2.5, SEND = 1.0;
	const int D = plant ? 2 : 1; // the fixed input delay in ticks
	std::vector<double> ack;
	// sweep arrival phase across a tick at fine granularity
	for (int q = 0; q < 10000; q++) {
		double phase = (double)q / 10000.0 * TICK;      // arrival time within the current tick [0,50)
		double t = phase;
		t += HOP;                                        // transport writes the intent to FDB
		// scheduled for tick T+D: wait to the next sim-tick boundary, then D-1 more whole ticks.
		double to_boundary = TICK - std::fmod(t, TICK);
		t += to_boundary + (double)(D - 1) * TICK;       // now at the scheduled sim tick start
		t += HOP;                                        // sim wrote the row; transport reads it
		t += SEND;                                       // and sends on its next send pass
		ack.push_back(t - phase);                        // input -> ack latency
	}
	std::sort(ack.begin(), ack.end());
	auto pct = [&](double p){ return ack[(size_t)(p * (ack.size() - 1))]; };
	double p50 = pct(0.50), p95 = pct(0.95), p99 = pct(0.99), mx = ack.back();
	if (plant) {
		// the gate is p95 < 100 AND p99 < 150; D=2 adds a whole extra tick and busts p95.
		if (p95 >= 100.0 || p99 >= 150.0) { std::printf("control: plant caught (D=2 busts the gate: p95 %.1f ms, p99 %.1f ms)\n", p95, p99); return 0; }
		std::printf("FAIL: plant not caught (D=2 p95 %.1f p99 %.1f ms)\n", p95, p99); return 1;
	}
	std::printf("delay_budget: D=1 fixed delay, TICK %.0f HOP %.1f -- ack p50 %.1f p95 %.1f p99 %.1f max %.1f ms\n", TICK, HOP, p50, p95, p99, mx);
	if (p95 < 100.0 && p99 < 150.0) { std::printf("  within the gate (p95<100, p99<150): D=1 is affordable, two colocated hops fit inside the delay tick\n"); return 0; }
	std::printf("FAIL: D=1 busts the gate (p95 %.1f, p99 %.1f)\n", p95, p99); return 1;
}
