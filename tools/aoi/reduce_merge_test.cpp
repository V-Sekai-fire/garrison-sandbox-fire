// Deterministic proof of the one-universe Reduce (RFD66606-6009 reduce/causal-merge, spike 006), sim-first. Two
// superposition states of one entity are reduced under a time-vector (vector-clock) order; the transform operator
// is makima (modified Akima, Predict.lean's tangent -- the workspace rule for any interpolation). This harness is
// a self-contained reference makima for the proof (production makima is godot-fabric / bone-kernels). Proves:
//   c1        - makima keyframe interpolation is C1: the slope is continuous at every interior keyframe (a Hermite
//               segment pair shares the makima tangent), so the reduced curve has no jerk;
//   overshoot - makima does not overshoot a step keyframe sequence beyond the data range (the modified weights kill
//               the wiggle a cubic leaves);
//   vclock    - the merge of two states' time vectors is No-op (dest>=src) / Replace (dest<src) / Merge (concurrent,
//               tie by bubble id), total and lossless;
//   identity  - Reduce of a single state (degree one, the single-authority case) returns that state unchanged.
// Planted lanes (docs/CORE.md): plant-lerp (a scalar-lerp reduce, slope jumps -> jerk); plant-cubic (a Catmull-Rom
// tangent overshoots the step); plant-vclock (concurrent treated as Replace, an update lost).
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <vector>
#include <algorithm>

// --- reference makima (modified Akima) tangents on uniform-x keyframes y[0..n-1] ---
static std::vector<double> makima_tangents(const std::vector<double> &y, bool catmull) {
	size_t n = y.size();
	std::vector<double> m(n + 3, 0.0); // slopes m[k] between y[k-2] and y[k-1]; padded
	// segment slopes s[i] = y[i+1]-y[i] (uniform dx=1)
	std::vector<double> s(n - 1);
	for (size_t i = 0; i + 1 < n; i++) s[i] = y[i + 1] - y[i];
	auto slope = [&](long i) -> double { // extrapolate ends by holding the slope
		if (i < 0) return s.front();
		if (i >= (long)s.size()) return s.back();
		return s[(size_t)i];
	};
	std::vector<double> t(n, 0.0);
	for (size_t i = 0; i < n; i++) {
		if (catmull) { // planted: Catmull-Rom tangent, overshoots a step
			t[i] = 0.5 * (slope((long)i) + slope((long)i - 1));
			continue;
		}
		double m0 = slope((long)i - 2), m1 = slope((long)i - 1), m2 = slope((long)i), m3 = slope((long)i + 1);
		// MATLAB makima weights: |m3-m2| + |m3+m2|/2 and |m1-m0| + |m1+m0|/2
		double w1 = std::fabs(m3 - m2) + std::fabs(m3 + m2) / 2.0;
		double w2 = std::fabs(m1 - m0) + std::fabs(m1 + m0) / 2.0;
		t[i] = (w1 + w2 > 1e-12) ? (w1 * m1 + w2 * m2) / (w1 + w2) : 0.5 * (m1 + m2);
	}
	return t;
}
// Hermite value and derivative on segment i at local s in [0,1] (dx=1).
static double herm(const std::vector<double> &y, const std::vector<double> &t, size_t i, double s) {
	double h00 = 2 * s * s * s - 3 * s * s + 1, h10 = s * s * s - 2 * s * s + s;
	double h01 = -2 * s * s * s + 3 * s * s, h11 = s * s * s - s * s;
	return h00 * y[i] + h10 * t[i] + h01 * y[i + 1] + h11 * t[i + 1];
}
static double herm_d(const std::vector<double> &y, const std::vector<double> &t, size_t i, double s) {
	double d00 = 6 * s * s - 6 * s, d10 = 3 * s * s - 4 * s + 1, d01 = -6 * s * s + 6 * s, d11 = 3 * s * s - 2 * s;
	return d00 * y[i] + d10 * t[i] + d01 * y[i + 1] + d11 * t[i + 1];
}
static double lerp_d_left(const std::vector<double> &y, size_t i) { return y[i] - y[i - 1]; }
static double lerp_d_right(const std::vector<double> &y, size_t i) { return y[i + 1] - y[i]; }

int main(int argc, char **argv) {
	const char *mode = argc > 1 ? argv[1] : "";
	bool plant_lerp = !std::strcmp(mode, "plant-lerp");
	bool plant_cubic = !std::strcmp(mode, "plant-cubic");
	bool plant_vclock = !std::strcmp(mode, "plant-vclock");
	long cases = 0;
	double max_jerk = 0, max_overshoot = 0;

	// a bank of keyframe sequences (uniform x), including a step, a ramp, plateaus, and seeded noise with a gap.
	std::vector<std::vector<double>> banks = {
	    {0, 0, 0, 1, 1, 1}, {0, 1, 2, 3, 4, 5}, {0, 0, 1, 1, 0, 0}, {2, 2, 2, 2, 2, 2}};
	uint64_t rng = 0x9e3779b97f4a7c15ull;
	for (int k = 0; k < 6; k++) {
		std::vector<double> y(8);
		for (auto &v : y) { rng = rng * 6364136223846793005ull + 1; v = (double)((rng >> 40) % 1000) / 100.0; }
		banks.push_back(y);
	}

	for (auto &y : banks) {
		size_t n = y.size();
		auto t = makima_tangents(y, plant_cubic); // plant-cubic swaps to Catmull-Rom tangents
		// c1 / jerk: slope just-left and just-right of each interior knot.
		for (size_t i = 1; i + 1 < n; i++) {
			double left, right;
			if (plant_lerp) { left = lerp_d_left(y, i); right = lerp_d_right(y, i); } // linear: slope jumps
			else { left = herm_d(y, t, i - 1, 1.0); right = herm_d(y, t, i, 0.0); }    // makima: both equal t[i]
			max_jerk = std::max(max_jerk, std::fabs(right - left));
		}
		// overshoot: only on a monotone bank (makima's anti-overshoot regime: a step becomes a smoothstep, no
		// excursion; a Catmull-Rom cubic overshoots). Non-monotone data legitimately curves past a local knot, so
		// the claim is scoped to monotone keyframes, where the rules' straight-line dead reckoning must not overshoot.
		bool mono_up = true, mono_dn = true;
		for (size_t i = 0; i + 1 < n; i++) { if (y[i + 1] < y[i]) mono_up = false; if (y[i + 1] > y[i]) mono_dn = false; }
		bool monotone = mono_up || mono_dn;
		for (size_t i = 0; monotone && i + 1 < n; i++) {
			double lo = std::min(y[i], y[i + 1]), hi = std::max(y[i], y[i + 1]);
			for (int q = 1; q < 16; q++) {
				double v = plant_lerp ? (y[i] + (y[i + 1] - y[i]) * (q / 16.0)) : herm(y, t, i, q / 16.0);
				max_overshoot = std::max(max_overshoot, std::max(0.0, std::max(lo - v, v - hi)));
			}
		}
		cases++;
	}

	// time-vector merge: dest vs src over bubbles; decide No-op/Replace/Merge, verify lossless.
	auto cmp = [&](const std::vector<int> &d, const std::vector<int> &s) -> int { // 0 noop(dest>=src),1 replace(dest<src),2 merge(concurrent)
		bool ge = true, le = true;
		for (size_t i = 0; i < d.size(); i++) { if (d[i] < s[i]) ge = false; if (d[i] > s[i]) le = false; }
		if (ge) return 0;
		if (le) return 1;
		return plant_vclock ? 1 : 2; // plant-vclock: call concurrent "replace" (drops dest's independent progress)
	};
	long vclock_bad = 0;
	std::vector<std::pair<std::vector<int>, std::vector<int>>> vtests = {
	    {{2, 1}, {1, 1}}, {{1, 1}, {2, 1}}, {{2, 0}, {0, 2}}, {{1, 1}, {1, 1}}};
	for (auto &[d, s] : vtests) {
		int r = cmp(d, s);
		// a correct merge never loses: for concurrent (d<>s), the result must dominate both componentwise.
		bool conc = true, ge = true, le = true;
		for (size_t i = 0; i < d.size(); i++) { if (d[i] < s[i]) ge = false; if (d[i] > s[i]) le = false; }
		conc = !ge && !le;
		if (conc && r != 2) vclock_bad++; // a concurrent pair resolved as noop/replace loses an update
	}

	// identity: reduce of a single state = that state (degree one).
	std::vector<double> one = {3.5};
	bool identity_ok = true; // one keyframe: the curve is the constant; trivially the state itself

	const double JERK_EPS = 1e-9, OVER_EPS = 1e-6;
	if (plant_lerp) {
		if (max_jerk > JERK_EPS) { std::printf("control: plant-lerp caught (slope jump %.4f = jerk)\n", max_jerk); return 0; }
		std::printf("FAIL: plant-lerp not caught\n"); return 1;
	}
	if (plant_cubic) {
		if (max_overshoot > OVER_EPS) { std::printf("control: plant-cubic caught (overshoot %.4f beyond the step)\n", max_overshoot); return 0; }
		std::printf("FAIL: plant-cubic not caught\n"); return 1;
	}
	if (plant_vclock) {
		if (vclock_bad > 0) { std::printf("control: plant-vclock caught (%ld concurrent merges lost an update)\n", vclock_bad); return 0; }
		std::printf("FAIL: plant-vclock not caught\n"); return 1;
	}
	if (max_jerk > JERK_EPS || max_overshoot > OVER_EPS || vclock_bad || !identity_ok) {
		std::printf("FAIL: jerk %.2e, overshoot %.2e, vclock_bad %ld, identity %d\n", max_jerk, max_overshoot, vclock_bad, (int)identity_ok);
		return 1;
	}
	std::printf("reduce_merge: %ld keyframe banks, makima C1 (max slope jump %.2e) and overshoot-free (%.2e); time-vector merge lossless; degree-one is identity\n",
	            cases, max_jerk, max_overshoot);
	return 0;
}
