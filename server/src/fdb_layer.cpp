#include "fdb_layer.hpp"
#include <foundationdb/fdb_c_apiversion.g.h>
#define FDB_API_VERSION FDB_LATEST_API_VERSION
#include <chrono>
#include <functional>
#include <cstdio>
#include <cstring>
#include <foundationdb/fdb_c.h>
#include <thread>

static bool check(fdb_error_t e, const char *what) {
	if (e) fprintf(stderr, "fdb: %s: %s\n", what, fdb_get_error(e));
	return e == 0;
}

static void put_str(std::string &k, const char *s) {
	k += '\x02';
	for (; *s; s++) {
		k += *s;
		if (*s == '\0') k += '\xff';
	}
	k += '\0';
}

static void put_int(std::string &k, int64_t v) {
	// the tuple layer's positive integer: 0x14 + byte count, big-endian
	if (v == 0) {
		k += '\x14';
		return;
	}
	uint8_t b[8];
	int n = 0;
	for (uint64_t u = (uint64_t)v; u; u >>= 8) b[n++] = (uint8_t)u;
	k += (char)(0x14 + n);
	for (int i = n - 1; i >= 0; i--) k += (char)b[i];
}

std::string tuple_key(const char *kind, int64_t id) {
	std::string k;
	put_str(k, "tidepool");
	put_str(k, kind);
	if (id >= 0) put_int(k, id);
	return k;
}

bool FdbLayer::open(const std::string &cluster_file) {
	int v = fdb_get_max_api_version();
	if (v > FDB_API_VERSION) v = FDB_API_VERSION;
	if (!check(fdb_select_api_version(v), "select_api_version")) return false;
	if (!check(fdb_setup_network(), "setup_network")) return false;
	std::thread([] { check(fdb_run_network(), "run_network"); }).detach();
	if (!check(fdb_create_database(cluster_file.empty() ? nullptr : cluster_file.c_str(), &db_), "create_database"))
		return false;
	fprintf(stderr, "fdb: api version %d, cluster file %s\n", v, cluster_file.empty() ? "(default)" : cluster_file.c_str());
	return true;
}

static bool run(FDBDatabase *db, const std::function<void(FDBTransaction *)> &body, int64_t timeout_ms) {
	FDBTransaction *tr;
	if (!check(fdb_database_create_transaction(db, &tr), "create_transaction")) return false;
	(void)fdb_transaction_set_option(tr, FDB_TR_OPTION_TIMEOUT, (const uint8_t *)&timeout_ms, 8);
	bool ok = false;
	for (int attempt = 0; attempt < 5; attempt++) {
		body(tr);
		FDBFuture *f = fdb_transaction_commit(tr);
		(void)fdb_future_block_until_ready(f);
		fdb_error_t e = fdb_future_get_error(f);
		fdb_future_destroy(f);
		if (!e) {
			ok = true;
			break;
		}
		FDBFuture *r = fdb_transaction_on_error(tr, e);
		(void)fdb_future_block_until_ready(r);
		fdb_error_t e2 = fdb_future_get_error(r);
		fdb_future_destroy(r);
		if (e2) {
			check(e2, "commit");
			break;
		}
	}
	fdb_transaction_destroy(tr);
	return ok;
}

bool FdbLayer::reset() {
	std::string b = tuple_key(""), e;
	b.resize(b.size() - 2); // ("tidepool") alone: drop the empty string's 0x02 0x00
	e = b + '\xff';
	return run(db_, [&](FDBTransaction *tr) {
		fdb_transaction_clear_range(tr, (const uint8_t *)b.data(), (int)b.size(), (const uint8_t *)e.data(), (int)e.size());
	}, 10000);
}

void FdbLayer::set_player(uint32_t id, const uint8_t *row, size_t n) {
	ops_.push_back({false, tuple_key("player", id), std::string((const char *)row, n)});
}
void FdbLayer::set_name(uint32_t id, const std::string &name) { ops_.push_back({false, tuple_key("name", id), name}); }
void FdbLayer::clear_player(uint32_t id) {
	ops_.push_back({true, tuple_key("player", id), {}});
	ops_.push_back({true, tuple_key("name", id), {}});
}
void FdbLayer::set_tick(uint32_t, const uint8_t *row, size_t n) {
	ops_.push_back({false, tuple_key("tick"), std::string((const char *)row, n)});
}

bool FdbLayer::commit() {
	auto t0 = std::chrono::steady_clock::now();
	bool ok = run(db_, [&](FDBTransaction *tr) {
		for (auto &o : ops_) {
			if (o.clear) fdb_transaction_clear(tr, (const uint8_t *)o.key.data(), (int)o.key.size());
			else
				fdb_transaction_set(tr, (const uint8_t *)o.key.data(), (int)o.key.size(), (const uint8_t *)o.val.data(),
				                    (int)o.val.size());
		}
	}, 1000);
	last_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
	rows += ops_.size();
	ops_.clear();
	commits++;
	if (!ok) failures++;
	return ok;
}
