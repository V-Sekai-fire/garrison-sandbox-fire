// L2: per-tick FDB commit latency at 20 Hz (CHANGELOG.md, rounds 1 and 2).
// l2_commit <players> <seed> <ticks> <mode> [arg]: mode 0 one transaction a tick setting one row a player (32-byte
// key, 64-byte value); mode 1 (planted) one transaction a row; mode 2 one transaction a tick setting only the rows
// of players that moved, each moving with probability arg (0..1); mode 3 the tick's rows split by player index into
// arg transactions whose commits are issued together. Prints p50, p99 and max tick latency in ms, and the mean
// rows a tick.
#define FDB_API_VERSION 740
#include <foundationdb/fdb_c.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static void *net(void *a) {
	(void)a;
	fdb_run_network();
	return NULL;
}
static void check(fdb_error_t e, const char *w) {
	if (e) {
		fprintf(stderr, "%s: %s\n", w, fdb_get_error(e));
		exit(1);
	}
}
static double now_ms(void) {
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}
static uint64_t rs;
static uint64_t rnd(void) {
	rs ^= rs << 13;
	rs ^= rs >> 7;
	rs ^= rs << 17;
	return rs;
}
static int cmp(const void *a, const void *b) {
	double x = *(const double *)a, y = *(const double *)b;
	return (x > y) - (x < y);
}
static void commit(FDBTransaction *tr) {
	FDBFuture *f = fdb_transaction_commit(tr);
	check(fdb_future_block_until_ready(f), "block");
	check(fdb_future_get_error(f), "commit");
	fdb_future_destroy(f);
}
static void put(FDBTransaction *tr, int seed, int i) {
	uint8_t k[32], v[64];
	memset(k, 0, sizeof k);
	snprintf((char *)k, sizeof k, "gv/l2/%d/%08d", seed, i);
	for (int j = 0; j < 64; j++) v[j] = (uint8_t)rnd();
	fdb_transaction_set(tr, k, 32, v, 64);
}
int main(int argc, char **argv) {
	if (argc != 5 && argc != 6) return 2;
	int n = atoi(argv[1]), seed = atoi(argv[2]), ticks = atoi(argv[3]), mode = atoi(argv[4]);
	double arg = argc == 6 ? atof(argv[5]) : 0;
	int k = mode == 3 ? (int)arg : 1;
	if (mode == 3 && (k < 1 || k > 64)) return 2;
	uint64_t moveCut = (uint64_t)(arg * 4294967296.0);
	long rowsTotal = 0;
	rs = 0x9E3779B97F4A7C15ull * (uint64_t)(seed + 1);
	check(fdb_select_api_version(FDB_API_VERSION), "api");
	check(fdb_setup_network(), "network");
	pthread_t th;
	pthread_create(&th, NULL, net, NULL);
	FDBDatabase *db;
	check(fdb_create_database(NULL, &db), "db");
	double *lat = malloc(sizeof(double) * ticks);
	double next = now_ms();
	for (int t = 0; t < ticks; t++) {
		double t0 = now_ms();
		FDBTransaction *tr;
		if (mode == 0) {
			check(fdb_database_create_transaction(db, &tr), "tr");
			for (int i = 0; i < n; i++) put(tr, seed, i);
			commit(tr);
			fdb_transaction_destroy(tr);
			rowsTotal += n;
		} else if (mode == 2) {
			check(fdb_database_create_transaction(db, &tr), "tr");
			for (int i = 0; i < n; i++)
				if ((rnd() >> 32) < moveCut) {
					put(tr, seed, i);
					rowsTotal++;
				}
			commit(tr);
			fdb_transaction_destroy(tr);
		} else if (mode == 3) {
			FDBTransaction *trs[64];
			FDBFuture *fs[64];
			for (int j = 0; j < k; j++) {
				check(fdb_database_create_transaction(db, &trs[j]), "tr");
				for (int i = j * n / k; i < (j + 1) * n / k; i++) put(trs[j], seed, i);
			}
			for (int j = 0; j < k; j++) fs[j] = fdb_transaction_commit(trs[j]);
			for (int j = 0; j < k; j++) {
				check(fdb_future_block_until_ready(fs[j]), "block");
				check(fdb_future_get_error(fs[j]), "commit");
				fdb_future_destroy(fs[j]);
				fdb_transaction_destroy(trs[j]);
			}
			rowsTotal += n;
		} else {
			for (int i = 0; i < n; i++) {
				check(fdb_database_create_transaction(db, &tr), "tr");
				put(tr, seed, i);
				commit(tr);
				fdb_transaction_destroy(tr);
			}
			rowsTotal += n;
		}
		lat[t] = now_ms() - t0;
		next += 50.0;
		double wait = next - now_ms();
		if (wait > 0) {
			struct timespec s = { 0, (long)(wait * 1e6) };
			nanosleep(&s, NULL);
		} else {
			next = now_ms();
		}
	}
	FDBTransaction *tr;
	check(fdb_database_create_transaction(db, &tr), "tr");
	char b[32];
	snprintf(b, sizeof b, "gv/l2/%d/", seed);
	char e[32];
	snprintf(e, sizeof e, "gv/l2/%d0", seed);
	fdb_transaction_clear_range(tr, (uint8_t *)b, (int)strlen(b), (uint8_t *)e, (int)strlen(e));
	commit(tr);
	fdb_transaction_destroy(tr);
	qsort(lat, ticks, sizeof(double), cmp);
	printf("players %d seed %d mode %d arg %g p50 %.2f p99 %.2f max %.2f rows %.0f\n", n, seed, mode, arg,
	       lat[ticks / 2], lat[(int)(ticks * 0.99)], lat[ticks - 1], (double)rowsTotal / ticks);
	fdb_database_destroy(db);
	check(fdb_stop_network(), "stop");
	pthread_join(th, NULL);
	return 0;
}
