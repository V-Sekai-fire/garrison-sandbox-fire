/* circle_run and member_at (server/src/phase_gen.c, generated from server/lean/GarrisonPhase.lean) against the
 * answers Lean's specification gives (server/lean/PhaseVectors.lean writes them; Trust-Lean's evaluator agrees).
 * A second argument plants a wrong expected answer in the first case of each kind, which must be caught.
 * Usage: phase_test <phase_vectors.txt> [plant] */
#include "phase_gen.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>

static uint32_t *readn(FILE *f, size_t n) {
	uint32_t *p = malloc((n ? n : 1) * sizeof *p);
	for (size_t i = 0; i < n; i++)
		if (fscanf(f, "%" SCNu32, &p[i]) != 1) exit(3);
	return p;
}

int main(int argc, char **argv) {
	if (argc < 2) return 2;
	FILE *f = fopen(argv[1], "r");
	if (!f) return 2;
	int plant = argc > 2, pc = 0, pm = 0;
	unsigned circles = 0, members = 0, badc = 0, badm = 0;
	char kind[2];
	while (fscanf(f, "%1s", kind) == 1) {
		if (kind[0] == 'C') {
			uint32_t vx, vy, a, b, r, r2, n0;
			size_t len, ns;
			if (fscanf(f, "%" SCNu32 " %" SCNu32 " %" SCNu32 " %" SCNu32 " %" SCNu32 " %" SCNu32 " %" SCNu32 " %zu", &vx, &vy, &a, &b, &r, &r2, &n0, &len) != 8) return 3;
			uint32_t *qx = readn(f, len), *qy = readn(f, len);
			if (fscanf(f, "%zu", &ns) != 1) return 3;
			uint32_t *want = readn(f, ns);
			if (plant && !pc && ns) want[0] ^= 1, pc = 1;
			uint32_t *out = calloc(n0 + (b - a) + 1, sizeof *out), *tmp = calloc((b - a) + 1, sizeof *tmp);
			uint32_t m = circle_run(vx, vy, a, b, qx, qy, r, r2, out, n0, tmp);
			int ok = m == n0 + ns;
			for (size_t i = 0; ok && i < ns; i++) ok = out[n0 + i] == want[i];
			badc += !ok, circles++;
			free(qx), free(qy), free(want), free(out), free(tmp);
		} else if (kind[0] == 'M') {
			size_t n;
			if (fscanf(f, "%zu", &n) != 1) return 3;
			uint32_t *hx = readn(f, n), *hy = readn(f, n), *hid = readn(f, n), q[5];
			for (int i = 0; i < 5; i++) if (fscanf(f, "%" SCNu32, &q[i]) != 1) return 3;
			if (plant && !pm) q[4] ^= 1, pm = 1;
			badm += member_at(hx, hy, hid, q[0], q[1], q[2], q[3]) != q[4], members++;
			free(hx), free(hy), free(hid);
		} else return 3;
	}
	printf("circle_run: %u cases, %u differ from Lean; member_at: %u cases, %u differ%s\n", circles, badc, members, badm,
	       plant ? " (planted)" : "");
	return plant ? !(badc > 0 && badm > 0) : (badc != 0 || badm != 0);
}
