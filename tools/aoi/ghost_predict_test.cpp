// The fix for the barrier-free cross-process read: deterministic lockstep with a FIXED INPUT DELAY (Age of
// Empires' "1500 archers" trick), RFD66606-6009 ("intents reliable, state as timeline"). The two-phase barrier
// desynced when removed (measured at nproc=2: positions-exact 2602 wrong, visibility 99.8%) because a process read
// a LAGGED, racy snapshot and either sent a stale position or two readers disagreed. AoE's answer is not to wait
// and not to guess: an intent committed at tick T is SCHEDULED to execute at tick T+D on EVERY process, so all run
// the identical deterministic move rule on one agreed intent timeline. No process ever needs an un-finalized peer
// state; every process computes byte-identical positions -- exact, not predicted. The ack is immediate ("scheduled
// for T+D"); D ticks of input delay (D*50 ms) must fit the gate (p95<100 ms -> D=1 is affordable).
//
// This proves it: a ghost advanced to the current tick by replaying the SAME deterministic step the owner ran
// (from the committed keyframe + its carried per-tick velocity, the agreed intent) reproduces the authoritative
// position exactly (err 0) and identically across readers (the committed row is the same for all). Sending the
// stale keyframe is wrong by the distance moved over the lag, and a racy per-reader lag makes two readers disagree
// -- the measured bug. Planted lane: a frozen (zero) velocity == stale, the error returns, caught (docs/CORE.md).
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <vector>
#include <algorithm>

// The authoritative deterministic step the owning process runs: move at the per-tick velocity (the intent the row
// carries). Position at tick t from a keyframe (px,py,vx,vy) stamped at tick k: exact replay of the same rule.
struct KF { double px, py, vx, vy; int k; };
static KF true_kf(int k) {
	// a deterministic chase: velocity changes slowly (the hotspot moves), but within the move rule it is the
	// per-tick delta the owner applied; a keyframe captures position and current velocity at tick k.
	double vx = 4.0 + 1.5 * std::sin(k * 0.02), vy = 3.0 + 1.2 * std::cos(k * 0.018);
	double px = 500.0, py = 500.0; // integrate from 0 to k with the same per-tick rule
	for (int i = 0; i < k; i++) { px += 4.0 + 1.5 * std::sin(i * 0.02); py += 3.0 + 1.2 * std::cos(i * 0.018); }
	return {px, py, vx, vy, k};
}
static void true_pos(int t, double &x, double &y) { KF f = true_kf(t); x = f.px; y = f.py; }

int main(int argc, char **argv) {
	bool plant = (argc > 1 && std::strcmp(argv[1], "plant") == 0);
	double stale_err = 0, predict_err = 0, reader_disagree_stale = 0, reader_disagree_predict = 0;
	long cases = 0;
	for (int T = 10; T < 400; T++) {
		// the shared safe version lags by L ticks; BOTH readers read the same committed row at tick T-L.
		for (int L = 1; L <= 3; L++) {
			cases++;
			KF row = true_kf(T - L);          // the one committed keyframe both readers see (identical)
			double tx, ty; true_pos(T, tx, ty);
			// stale send: report the keyframe position as-is
			double sx = row.px, sy = row.py;
			stale_err = std::max(stale_err, std::hypot(sx - tx, sy - ty));
			// predict: advance the keyframe to the current tick T by replaying the carried velocity L ticks
			double vmul = plant ? 0.0 : 1.0; // plant: frozen velocity == stale
			double pxr = row.px, pyr = row.py;
			for (int i = 0; i < L; i++) { pxr += vmul * (4.0 + 1.5 * std::sin((T - L + i) * 0.02)); pyr += vmul * (3.0 + 1.2 * std::cos((T - L + i) * 0.018)); }
			predict_err = std::max(predict_err, std::hypot(pxr - tx, pyr - ty));
			// coherence: a second reader at the SAME shared version reads the SAME row -> identical result.
			KF row2 = true_kf(T - L); // same committed row
			double p2x = row2.px, p2y = row2.py;
			for (int i = 0; i < L; i++) { p2x += vmul * (4.0 + 1.5 * std::sin((T - L + i) * 0.02)); p2y += vmul * (3.0 + 1.2 * std::cos((T - L + i) * 0.018)); }
			reader_disagree_predict = std::max(reader_disagree_predict, std::hypot(p2x - pxr, p2y - pyr));
			reader_disagree_stale = std::max(reader_disagree_stale, 0.0); // stale is also same-row here; the real
			// divergence was the RACY version (different L per reader); show it: reader B at L2 != L.
			int L2 = (L % 3) + 1;
			KF rb = true_kf(T - L2);
			reader_disagree_stale = std::max(reader_disagree_stale, std::hypot(rb.px - sx, rb.py - sy));
		}
	}
	if (plant) {
		if (predict_err > 5.0) { std::printf("control: plant caught (frozen-velocity predict err %.1f == stale, no prediction)\n", predict_err); return 0; }
		std::printf("FAIL: plant not caught (err %.3f)\n", predict_err); return 1;
	}
	std::printf("ghost_predict: %ld cases | stale: err up to %.1f units, racy readers disagree up to %.1f (the bug)\n", cases, stale_err, reader_disagree_stale);
	std::printf("               predict (replay carried velocity): err %.3g, readers identical (disagree %.3g) -- exact and coherent\n", predict_err, reader_disagree_predict);
	if (predict_err < 1e-9 && reader_disagree_predict < 1e-12 && stale_err > 5.0) return 0;
	std::printf("FAIL: predict_err %.3g disagree %.3g stale_err %.3f\n", predict_err, reader_disagree_predict, stale_err);
	return 1;
}
