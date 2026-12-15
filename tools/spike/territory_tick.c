/* The simplest territorial tick that works (Gall's law), in MicroC: fixed arrays, no allocation, deterministic, the
 * style of the Trust-Lean kernels (morton2d_gen.c, scan_run_gen.c). One territory process's tick, pure: given its
 * tile players and their move intents, and the tile+halo neighbours, it (1) advances each tile player one step by
 * its intent (the move rule, clamped to the world) and (2) computes each tile player's AOI view -- the neighbours
 * within AOI_Q quantized units. The server's run_block/build_view do this richly; this is the seed that works and
 * grows. Deterministic and allocation-free, so it runs under the FDB simulator and is provable. */
#include <stdint.h>

#define WORLD_Q 1000000  /* world extent, fixed-point units */
#ifndef AOI_Q
#define AOI_Q 15000      /* 150.0 units in the same fixed point (x100) */
#endif

/* advance one tile player by its intent, clamped to [0, WORLD_Q]. Returns the new x,y through out params. */
void tt_move(int32_t x, int32_t y, int32_t dx, int32_t dy, int32_t *out_x, int32_t *out_y) {
	int32_t nx = x + dx, ny = y + dy;
	if (nx < 0) nx = 0; else if (nx > WORLD_Q) nx = WORLD_Q;
	if (ny < 0) ny = 0; else if (ny > WORLD_Q) ny = WORLD_Q;
	*out_x = nx;
	*out_y = ny;
}

/* is neighbour (bx,by) within the AOI of viewer (ax,ay)? squared-distance compare, no float, no sqrt. */
int tt_in_aoi(int32_t ax, int32_t ay, int32_t bx, int32_t by) {
	int64_t ddx = (int64_t)ax - bx, ddy = (int64_t)ay - by;
	return (ddx * ddx + ddy * ddy) <= (int64_t)AOI_Q * AOI_Q;
}

/* The territorial tick: for each of nt tile players (positions tx,ty; intents idx,idy), write the moved position
 * into tx,ty and, for each, append the ids of the neighbours (nn candidates at nx,ny with id nid, the tile+halo)
 * within AOI into view_ids, with per-player counts in view_cnt. view_ids must hold at least nt*nn; returns the
 * total view entries written. Pure over its arrays; the driver supplies them from the FDB store. */
uint32_t tt_tick(int32_t *tx, int32_t *ty, const int32_t *idx, const int32_t *idy, uint32_t nt,
                 const int32_t *nx, const int32_t *ny, const uint32_t *nid, uint32_t nn,
                 uint32_t *view_ids, uint32_t *view_cnt) {
	uint32_t w = 0;
	uint32_t i;
	/* view first, against the committed (pre-move) snapshot -- the fixed-delay rule: a tick's view is of last
	 * tick's world, so every process computes the same view regardless of move order (determinism). */
	for (i = 0; i < nt; i++) {
		uint32_t c = 0, j;
		for (j = 0; j < nn; j++) {
			if (tt_in_aoi(tx[i], ty[i], nx[j], ny[j])) {
				view_ids[w++] = nid[j];
				c++;
			}
		}
		view_cnt[i] = c;
	}
	/* then advance each tile player one step (this tick's committed state, read next tick). */
	for (i = 0; i < nt; i++) {
		tt_move(tx[i], ty[i], idx[i], idy[i], &tx[i], &ty[i]);
	}
	return w;
}

#ifndef KEEP_Q
#define KEEP_Q 15500     /* 155.0 units: a visible neighbour is kept out to here (AOI hysteresis, docs/CORE.md) */
#endif

/* within the keep radius (155)? */
int tt_in_keep(int32_t ax, int32_t ay, int32_t bx, int32_t by) {
	int64_t ddx = (int64_t)ax - bx, ddy = (int64_t)ay - by;
	return (ddx * ddx + ddy * ddy) <= (int64_t)KEEP_Q * KEEP_Q;
}

/* AOI view with hysteresis for one viewer at (ax,ay) over nn neighbours (nx,ny,nid): a neighbour already visible
 * last tick (prev[j] != 0) is kept while within KEEP_Q; a new one enters only within AOI_Q. Writes the now-visible
 * ids into vis (and sets is_new per entry: 1 = entered this tick), returns the count. Pure, no allocation. */
uint32_t tt_view_hyst(int32_t ax, int32_t ay, const int32_t *nx, const int32_t *ny, const uint32_t *nid,
                      const uint8_t *prev, uint32_t nn, uint32_t *vis, uint8_t *is_new) {
	uint32_t c = 0, j;
	for (j = 0; j < nn; j++) {
		int in_aoi = tt_in_aoi(ax, ay, nx[j], ny[j]);
		int kept = prev[j] && tt_in_keep(ax, ay, nx[j], ny[j]);
		if (in_aoi || kept) {
			vis[c] = nid[j];
			is_new[c] = (uint8_t)(in_aoi && !prev[j]); /* entered: in AOI now, not visible before */
			c++;
		}
	}
	return c;
}
