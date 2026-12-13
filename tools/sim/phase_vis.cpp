// Phase visibility (round 4): a pair (v, q) is evaluated only on q's due tick ((t + id_q) % 4 == 0) or when q is
// within 50 of v. At q's due tick: member = within 150 at q's previous due tick (both positions from 4-tick
// history) or on v's band list (visible beyond 150 then) or on v's enters list (entered near since then); visible
// now = within 150, or member and within 155. Rows: visible at the due tick; members (or new near enters) within
// 50 on other ticks. A respawn (q or v) is a new identity. Checked every pair and tick against the rules (no row
// beyond 155.5; a visible q within 50 gets a row; a visible q a row at least every 4 ticks; within 150 for 5 ticks
// -> visible; beyond 155 for 5 ticks -> not). Work: due candidates within 155 now and then (two queries) plus
// near candidates, against today's: candidates within 155 every tick plus two passes over the visible set.
// Build: c++ -std=c++20 -O2 -o phase_vis tools/sim/phase_vis.cpp
// Usage: phase_vis <players> <ticks> <plant: 0, 1 forget near enters, 2 near radius 40> [seed]
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <set>
#include <vector>
static uint64_t rs = 7;
static double rnd() { rs ^= rs << 13, rs ^= rs >> 7, rs ^= rs << 17; return (rs >> 11) * (1.0 / 9007199254740992.0); }
int main(int argc, char **argv) {
	const int N = atoi(argv[1]), T = atoi(argv[2]), plant = atoi(argv[3]); if (argc > 4) rs = strtoull(argv[4], 0, 10);
	const double SP = 5, AOI = 150, KEEP = 155, NEAR = plant == 2 ? 40 : 50, NEVER = 155.5; const int H = 5;
	std::vector<double> x(N), y(N); std::vector<uint32_t> gen(N, 0), id(N);
	for (int i = 0; i < N; i++) id[i] = (uint32_t)(i * 2654435761u >> 7);
	std::vector<std::vector<double>> hx(H, std::vector<double>(N)), hy(H, std::vector<double>(N));
	std::vector<std::vector<uint32_t>> hg(H, std::vector<uint32_t>(N));
	auto place = [&](int i) { double r = 140 * std::sqrt(rnd()), a = 6.2831853 * rnd(); x[i] = 1000 + r * std::cos(a), y[i] = 1000 + r * std::sin(a); };
	for (int i = 0; i < N; i++) place(i);
	std::vector<std::set<std::pair<int, uint32_t>>> band(N), enters(N); // (q, gen q)
	std::vector<uint8_t> vis((size_t)N * N, 0), cl((size_t)N * N, 0); std::vector<uint64_t> pg((size_t)N * N, 0);
	std::vector<int> last_row((size_t)N * N, -1000), in150((size_t)N * N, 0), out155((size_t)N * N, 0);
	long long viol[7] = {}, work_new = 0, work_old = 0, oldvis = 0;
	for (int t = 0; t < T; t++) {
		for (int i = 0; i < N; i++) {
			if (rnd() < 0.001) { place(i); gen[i]++; band[i].clear(); enters[i].clear(); continue; }
			double a = 6.2831853 * rnd(), ux = std::cos(a), uy = std::sin(a), cx = 1000 - x[i], cy = 1000 - y[i], cl = std::hypot(cx, cy);
			if (cl > 60) ux += cx / cl, uy += cy / cl;
			double l = std::hypot(ux, uy); if (l > 0) x[i] += SP * ux / l, y[i] += SP * uy / l;
		}
		int h = t % H; hx[h] = x, hy[h] = y, hg[h] = gen;
		const int hp = (t + H - 4) % H; // 4 ticks ago
		for (int v = 0; v < N; v++) {
			bool vold = t >= 4 && hg[hp][v] == gen[v];
			for (int q = 0; q < N; q++) {
				if (q == v) continue;
				size_t k = (size_t)v * N + q;
				uint64_t g = ((uint64_t)gen[v] << 32) | gen[q];
				if (pg[k] != g) pg[k] = g, last_row[k] = -1000, in150[k] = out155[k] = 0, vis[k] = 0, cl[k] = 0; // a new identity: the server sends LEAVE for the old one
				double d = std::hypot(x[q] - x[v], y[q] - y[v]);
				if (d <= KEEP) work_old++;
				if (vis[k]) oldvis += 2; // today's stamp and diff passes
				// the server's view of the pair, from history only: at q's last due tick td (t when due now), within 150
				// of v then (both positions from history, same identities), or on v's enters list
				int phase = (int)((t + id[q]) % 4), td = t - phase; bool due = phase == 0, row = false;
				auto key = std::make_pair(q, gen[q]);
				auto member_at = [&](int tt) -> bool {
					if (tt < 0 || t - tt >= H) return false;
					int hh = tt % H; if (hg[hh][q] != gen[q] || hg[hh][v] != gen[v]) return false;
					return std::hypot(hx[hh][q] - hx[hh][v], hy[hh][q] - hy[hh][v]) <= AOI;
				};
				bool enter = false, leave = false;
				if (due) {
					if (d <= KEEP) work_new++;
					bool was = member_at(t - 4) || enters[v].count(key); // what the server sent before this tick
					if (plant == 1) was = member_at(t - 4);
					if (std::hypot(hx[hp][q] - hx[hp][v], hy[hp][q] - hy[hp][v]) <= KEEP) work_new++; // the leave query
					enters[v].erase(key);
					bool now = d <= AOI; // no band list: leaving within 150 to 155 is allowed
					enter = now && !was, leave = !now && was, row = now;
				} else {
					bool m = member_at(td) || enters[v].count(key);
					if (plant == 1) m = member_at(td); // planted: forget the near enters
					if (d <= 50) {
						work_new++;
						if (m) row = d <= NEAR;
						else if (d <= AOI) { enters[v].insert(key); enter = true; row = true; }
					}
				}
				// the client: apply the events, then check them
				if (enter) { if (cl[k]) viol[5]++; cl[k] = 1; }
				if (leave) { if (!cl[k]) viol[5]++; cl[k] = 0; }
				if (row && !cl[k]) viol[6]++;
				vis[k] = cl[k];
				if (row) { last_row[k] = t; if (d > NEVER) viol[0]++; }
				if (vis[k] && d <= 50 && !row) viol[1]++;
				if (vis[k] && t - last_row[k] > 4 && t > 8) viol[2]++;
				in150[k] = d <= AOI ? in150[k] + 1 : 0;
				out155[k] = d > KEEP ? out155[k] + 1 : 0;
				if (in150[k] > 4 && !vis[k]) viol[3]++;
				if (out155[k] > 4 && vis[k]) viol[4]++;
			}
		}
	}
	printf("players %d ticks %d plant %d: beyond155.5 %lld near-missed %lld far-gap>4 %lld enter>4 %lld leave>4 %lld bad-events %lld row-unknown %lld | work %.3f of today's scan, %.3f of scan + stamp passes\n",
	       N, T, plant, viol[0], viol[1], viol[2], viol[3], viol[4], viol[5], viol[6], (double)work_new / work_old, (double)work_new / (work_old + oldvis));
	return (viol[0] + viol[1] + viol[2] + viol[3] + viol[4] + viol[5] + viol[6]) != 0;
}
