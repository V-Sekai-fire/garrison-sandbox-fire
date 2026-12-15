// SimFdb: a deterministic in-process FoundationDB emulation implementing the IFdb seam (RFD66606-6009), the FlowRV
// discipline applied to FDB. The world is an ordered std::map (key order == the tuple order the real driver uses,
// so range reads match); each commit records its read+write conflict ranges (the block colouring's guard_cells and
// its written keys) in a versioned write log, and a commit conflicts (strict serializability) if another commit
// wrote, after its read version, anything in its read ranges -- the same `not_committed` the real FDB raises, so
// the whole tick can run single-threaded and deterministic with no libfdb_c. Header-only; a follow-up swaps it
// into main behind a flag. inject_every / no_retry drive the fault lanes exactly as the real driver's knobs do.
#pragma once
#include "fdb_layer.hpp"
#include "z_box_scan.hpp"
#include <logicstore/StoreTuple.h>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <tuple>
#include <vector>

class SimFdb : public IFdb {
  public:
	bool open(const std::string &, int = 0) override { return true; }
	bool reset() override {
		std::lock_guard<std::mutex> g(m_);
		kv_.clear();
		writes_.clear();
		ver_ = 1;
		committed_max = -1;
		return true;
	}
	Warm warm(double, double, int, double) override { return {0, 0, 0, true}; }
	int64_t read_version() override {
		std::lock_guard<std::mutex> g(m_);
		return (int64_t)ver_;
	}
	void set_read_bar(int proc, uint32_t tick) override { set1(tuple_key("rbar", proc), std::string((const char *)&tick, 4)); }
	uint32_t read_bar_min(const char *kind, int nproc) override {
		std::lock_guard<std::mutex> g(m_);
		uint32_t mn = UINT32_MAX;
		for (int p = 0; p < nproc; p++) {
			auto it = kv_.find(tuple_key(kind, p));
			uint32_t v = 0;
			if (it != kv_.end() && it->second.size() >= 4) std::memcpy(&v, it->second.data(), 4);
			mn = std::min(mn, v);
		}
		return mn == UINT32_MAX ? 0 : mn;
	}
	bool commit_prows(int proc, uint32_t tick, const std::vector<std::pair<uint32_t, const uint8_t *>> &rows, const std::vector<uint32_t> &gone) override {
		std::lock_guard<std::mutex> g(m_);
		ver_++;
		for (auto &[id, row] : rows) kv_[tuple_key("prow", id)] = std::string((const char *)row, 40);
		for (uint32_t id : gone) kv_.erase(tuple_key("prow", id));
		uint32_t t = tick;
		kv_[tuple_key("bar", proc)] = std::string((const char *)&t, 4);
		commits++;
		this->rows += rows.size();
		committed_max = (int64_t)ver_;
		return true;
	}
	void mark_ready() override { set1(tuple_key("ready"), std::string(1, '\1')); }
	bool wait_ready(double) override {
		std::lock_guard<std::mutex> g(m_);
		return kv_.count(tuple_key("ready")) > 0;
	}
	void start(BlockTxn &b, int64_t rv) override { b.rv_ = rv; }
	bool finish(BlockTxn &b) override {
		std::lock_guard<std::mutex> g(m_);
		for (int attempt = 0; attempt < 20; attempt++) { // bounded, as the real driver's retry loop is
			bool inject = inject_every > 0 && (++attempts_ % inject_every == 0);
			if (!inject && !conflicts(b)) return apply(b);
			if (inject) injected++;
			else colour_conflicts++;
			failures++;
			if (no_retry) { b.clear(); return false; }
			retries++;
			b.rv_ = (int64_t)ver_; // a retry re-reads at the latest version, so a stale conflict clears
		}
		gave_up++;
		b.clear();
		return false;
	}
	bool read_block(uint32_t bl, std::string &out) override { return cat(tuple_key("block", bl), tuple_key("block", (int64_t)bl + 1), out); }
	bool read_world(std::string &out) override { return cat(tuple_key("block"), netphys::store::strinc(tuple_key("block")), out); }
	bool read_prows(std::string &out) override { return cat(tuple_key("prow"), netphys::store::strinc(tuple_key("prow")), out); }
	bool commit_intents(const std::vector<std::pair<uint32_t, const uint8_t *>> &sets, const std::vector<std::pair<uint32_t, uint32_t>> &clears) override {
		std::lock_guard<std::mutex> g(m_);
		ver_++;
		for (const auto &[mcell, intent] : sets) { uint32_t id; std::memcpy(&id, intent, 4); kv_[tuple_key2("intent", mcell, id)] = std::string((const char *)intent, 16); }
		for (const auto &[mcell, id] : clears) kv_.erase(tuple_key2("intent", mcell, id));
		commits++;
		return true;
	}
	bool read_intents(uint32_t mlo, uint32_t mhi, std::string &out) override {
		return cat(tuple_key("intent", mlo), tuple_key("intent", (int64_t)mhi + 1), out);
	}
	bool commit_crows(const std::vector<std::pair<uint32_t, const uint8_t *>> &sets, const std::vector<std::pair<uint32_t, uint32_t>> &clears) override {
		std::lock_guard<std::mutex> g(m_);
		ver_++;
		for (const auto &[mcell, row] : sets) { uint32_t id; std::memcpy(&id, row, 4); kv_[tuple_key2("crow", mcell, id)] = std::string((const char *)row, 40); }
		for (const auto &[mcell, id] : clears) kv_.erase(tuple_key2("crow", mcell, id));
		commits++; rows += sets.size(); return true;
	}
	bool read_crows_box(uint32_t xlo, uint32_t xhi, uint32_t ylo, uint32_t yhi, std::string &out) override {
		std::lock_guard<std::mutex> g(m_);
		out.clear();
		zbox::intervals(xlo, xhi, ylo, yhi, [&](uint32_t a, uint32_t c) {
			for (auto it = kv_.lower_bound(tuple_key("crow", a)); it != kv_.end() && it->first < tuple_key("crow", (int64_t)c + 1); ++it)
				if (it->second.size() == 40) out += it->second;
		});
		return true;
	}
	bool commit_results(const std::vector<std::pair<int, std::pair<uint32_t, std::string>>> &rows) override {
		std::lock_guard<std::mutex> g(m_); ver_++;
		for (const auto &[cp, idbytes] : rows) kv_[tuple_key2("result", cp, idbytes.first)] = idbytes.second;
		commits++; return true;
	}
	bool read_results(int proc, std::vector<std::pair<uint32_t, std::string>> &out) override {
		std::lock_guard<std::mutex> g(m_); out.clear();
		std::string lo = tuple_key2("result", proc, 0), hi = tuple_key2("result", proc, (int64_t)UINT32_MAX); hi += '\xff';
		for (auto it = kv_.lower_bound(lo); it != kv_.end() && it->first < hi; ++it)
			if (it->second.size() >= 4) { uint32_t id; std::memcpy(&id, it->second.data(), 4); out.push_back({id, it->second}); }
		return true;
	}

  private:
	std::mutex m_;
	std::map<std::string, std::string> kv_;
	std::vector<std::tuple<std::string, std::string, uint64_t>> writes_; // (begin, end, version) write-conflict ranges
	uint64_t ver_ = 1, attempts_ = 0;

	static bool overlap(const std::string &a0, const std::string &a1, const std::string &b0, const std::string &b1) {
		return a0 < b1 && b0 < a1;
	}
	bool conflicts(const BlockTxn &b) {
		for (auto &r : b.ranges_) // b's read-conflict ranges
			for (auto &[wb, we, wv] : writes_)
				if (wv > (uint64_t)b.rv_ && overlap(r.first, r.second, wb, we)) return true;
		return false;
	}
	bool apply(BlockTxn &b) {
		ver_++;
		for (auto &op : b.ops_) {
			if (op.clear && !op.val.empty()) {
				for (auto it = kv_.lower_bound(op.key); it != kv_.end() && it->first < op.val;) it = kv_.erase(it);
				writes_.emplace_back(op.key, op.val, ver_);
			} else if (op.clear) {
				kv_.erase(op.key);
				writes_.emplace_back(op.key, op.key + std::string(1, '\0'), ver_);
			} else {
				kv_[op.key] = op.val;
				writes_.emplace_back(op.key, op.key + std::string(1, '\0'), ver_);
			}
		}
		for (auto &r : b.ranges_) writes_.emplace_back(r.first, r.second, ver_); // the guard ranges are writes too
		commits++;
		rows += b.ops_.size();
		committed_max = (int64_t)ver_;
		b.clear();
		return true;
	}
	void set1(const std::string &k, const std::string &v) {
		std::lock_guard<std::mutex> g(m_);
		ver_++;
		kv_[k] = v;
	}
	bool cat(const std::string &lo, const std::string &hi, std::string &out) {
		std::lock_guard<std::mutex> g(m_);
		out.clear();
		for (auto it = kv_.lower_bound(lo); it != kv_.end() && it->first < hi; ++it) out += it->second;
		return true;
	}
};
