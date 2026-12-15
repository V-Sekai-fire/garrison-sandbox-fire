// The FoundationDB layer (RFD66606-6003): the world's rows live in FDB under the
// tuple subspace ("tidepool"). A tick is a set of block transactions: each block
// of players (a contiguous run of the spatial grid) sets its changed rows in its
// own strict-serializable transaction, built and committed on its own core.
// Blocks of one colour commit at the same time; every key a block writes is
// also a read-conflict range, so if two blocks of one colour ever touch the
// same row FDB refuses one of them (not_committed): the colouring is checked by
// FDB itself. Colours commit one after another; the tick's frames go out only
// after every block has committed.
#pragma once
#include <atomic>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

struct FDB_database;
struct FDB_transaction;
struct FDB_future;

class FdbLayer;

class BlockTxn {
  public:
	// A block's rows: one value, ("tidepool", "block", b) = n x (u32 id, 32-byte row).
	void set_block(uint32_t b, std::string packed);
	// Clear the block keys from b on (blocks no longer cut this tick).
	void clear_blocks_from(uint32_t b);
	// Clear a contiguous block-id range [lo, hi) (a process's own blocks only in multi-process).
	void clear_block_range(uint32_t lo, uint32_t hi);
	// Multi-process tick barrier: (("tidepool","bar",proc)) = tick (4 bytes).
	void set_bar(int proc, uint32_t tick);
	// The block owns cells [lo, hi]: one read and one write conflict range over
	// ("tidepool", "cell", lo..hi), so two blocks of one colour that share a
	// cell conflict, and FDB refuses the later one.
	void guard_cells(int proc, uint32_t lo, uint32_t hi);
	// The per-player row space (("tidepool","prow",id) -> 40-byte row): one key a player, overwritten every tick, so a
	// reader of the union world (another process) always sees the current row, with no braid kept-copies or stale blocks.
	void set_prow(uint32_t id, const uint8_t *row40);
	void clear_prow(uint32_t id);
	void set_name(uint32_t id, const std::string &name);
	void clear_name(uint32_t id);
	void set_tick(const uint8_t *row, size_t n);
	bool empty() const { return ops_.empty() && ranges_.empty(); }
	size_t size() const { return ops_.size(); }
	void clear() { ops_.clear(), ranges_.clear(); }

	struct Op {
		bool clear; // with a non-empty val: clear the range [key, val)
		std::string key, val;
	};

  private:
	friend class FdbLayer;
	friend class SimFdb;
	std::vector<Op> ops_;
	std::vector<std::pair<std::string, std::string>> ranges_; // read+write conflict ranges
	FDB_transaction *tr_ = nullptr;
	int64_t rv_ = 0; // the read version a non-fdb_c driver (SimFdb) commits at
	FDB_future *f_ = nullptr;
	int attempts_ = 0;
};

// The FoundationDB surface the server uses, abstract so the real (fdb_c) layer and a deterministic in-process
// emulation (the sim, RFD66606-6009) are interchangeable -- the FlowRV discipline: one seam, two drivers. The
// shared fault counters and the latency/commit knobs live here, read by callers through whichever driver is in use.
class IFdb {
  public:
	virtual ~IFdb() = default;
	// A warm-up run's result (warm()).
	struct Warm {
		double secs, worst_ms;
		int commits;
		bool settled;
	};
	virtual bool open(const std::string &cluster_file, int buggify_pct = 0) = 0;
	virtual bool reset() = 0;
	virtual Warm warm(double min_s, double max_s, int streak, double max_ms) = 0;
	virtual int64_t read_version() = 0;
	virtual uint32_t read_bar_min(const char *kind, int nproc) = 0;
	virtual void set_read_bar(int proc, uint32_t tick) = 0;
	virtual bool commit_prows(int proc, uint32_t tick, const std::vector<std::pair<uint32_t, const uint8_t *>> &rows, const std::vector<uint32_t> &gone) = 0;
	virtual void mark_ready() = 0;
	virtual bool wait_ready(double secs) = 0;
	virtual void start(BlockTxn &b, int64_t rv) = 0;
	virtual bool finish(BlockTxn &b) = 0; // false: given up after retries
	virtual bool read_block(uint32_t b, std::string &out) = 0;
	virtual bool read_world(std::string &out) = 0;
	virtual bool read_prows(std::string &out) = 0;
	// Step 10b intent stream (RFD66606-6010): a transport writes each of its players' intents keyed by the TERRITORY
	// the player's position falls in -- ("intent", mcell, id) -> 16-byte intent; a sim process reads its contiguous
	// Morton-cell range [mlo, mhi]. commit_intents writes this process's intents and clears vacated-cell keys;
	// read_intents concatenates the 16-byte intents in [mlo, mhi]. Proven routing: tools/aoi/intent_route_test.
	virtual bool commit_intents(const std::vector<std::pair<uint32_t, const uint8_t *>> &sets, const std::vector<std::pair<uint32_t, uint32_t>> &clears) = 0;
	virtual bool read_intents(uint32_t mlo, uint32_t mhi, std::string &out) = 0;
	// Full 40-byte rows keyed by Morton cell ("crow", mcell, id), for the territorial coarse read: a process writes
	// only its own players (commit_crows) and reads one tile grown by the halo as its exact Morton intervals
	// (read_crows_box, z_box_scan -> z_bigmin). Replaces the whole-world read when --territory-mp is on.
	virtual bool commit_crows(const std::vector<std::pair<uint32_t, const uint8_t *>> &sets, const std::vector<std::pair<uint32_t, uint32_t>> &clears) = 0;
	virtual bool read_crows_box(uint32_t xlo, uint32_t xhi, uint32_t ylo, uint32_t yhi, std::string &out) = 0;
	// Result relay (RFD66606-6010, spike 002): the bot connects its socket to one port, so only the connection
	// owner can send a player its frame. The territory owner builds the view and writes it keyed by the connection
	// owner ("result", conn_proc, id) -> view bytes; the connection owner reads its own contiguous ("result",
	// proc, *) range in one getRange and sends. The mirror of the intent stream (intents keyed by territory).
	virtual bool commit_results(const std::vector<std::pair<int, std::pair<uint32_t, std::string>>> &rows) = 0; // (conn_proc, (id, bytes))
	virtual bool read_results(int proc, std::vector<std::pair<uint32_t, std::string>> &out) = 0;
	// Shared counters, read through either driver.
	std::atomic<uint64_t> commits{0}, failures{0}, rows{0}, colour_conflicts{0};
	// Fault lanes. retries: errors retried; gave_up: commits abandoned after retries (rows lost); timeouts: commits
	// that missed commit_timeout_ms (also in gave_up). A timed-out commit can still land, so the block's next commit
	// may conflict once (1020) per timeout.
	std::atomic<uint64_t> retries{0}, gave_up{0}, injected{0}, timeouts{0};
	int inject_every = 0;           // gold lane: fail every Nth commit attempt (1020)
	bool no_retry = false;          // never retry a failed commit
	int64_t commit_timeout_ms = 40; // a tick's transaction (retries included) must land inside this
	// RFD66606-6009 latency gate (ns): how long the tick may still block on FDB; a wait that would pass it cancels
	// the transaction (timeouts + gave_up), and the block's next commit is the next viable entry. Negative: no gate.
	int64_t wait_left_ns = -1;
	// The highest version this driver's commits landed at, and when (steady clock ns): a valid read version for the
	// next commits, with no read-version round trip.
	int64_t committed_max = -1, committed_at_ns = 0;
	int64_t world_read_ms = 10; // step 10a: a one-shot read bounded under the tick; over it the read fails (a miss)
};

// The real driver: FoundationDB over libfdb_c.
class FdbLayer : public IFdb {
  public:
	bool open(const std::string &cluster_file, int buggify_pct = 0) override;
	bool reset() override;
	Warm warm(double min_s, double max_s, int streak, double max_ms) override;
	int64_t read_version() override;
	uint32_t read_bar_min(const char *kind, int nproc) override;
	void set_read_bar(int proc, uint32_t tick) override;
	bool commit_prows(int proc, uint32_t tick, const std::vector<std::pair<uint32_t, const uint8_t *>> &rows, const std::vector<uint32_t> &gone) override;
	void mark_ready() override;
	bool wait_ready(double secs) override;
	void start(BlockTxn &b, int64_t rv) override;
	bool finish(BlockTxn &b) override;
	bool timed_wait(struct FDB_future *f); // fdb_c-specific latency gate, internal to the real driver
	bool read_block(uint32_t b, std::string &out) override;
	bool read_world(std::string &out) override;
	bool read_prows(std::string &out) override;
	bool commit_intents(const std::vector<std::pair<uint32_t, const uint8_t *>> &sets, const std::vector<std::pair<uint32_t, uint32_t>> &clears) override;
	bool read_intents(uint32_t mlo, uint32_t mhi, std::string &out) override;
	bool commit_crows(const std::vector<std::pair<uint32_t, const uint8_t *>> &sets, const std::vector<std::pair<uint32_t, uint32_t>> &clears) override;
	bool read_crows_box(uint32_t xlo, uint32_t xhi, uint32_t ylo, uint32_t yhi, std::string &out) override;
	bool commit_results(const std::vector<std::pair<int, std::pair<uint32_t, std::string>>> &rows) override;
	bool read_results(int proc, std::vector<std::pair<uint32_t, std::string>> &out) override;

  private:
	FDB_database *db_ = nullptr;
	uint64_t attempts_seen_ = 0;
};

// The tuple encoding of ("tidepool", kind, id) and ("tidepool", kind).
std::string tuple_key(const char *kind, int64_t id = -1);
std::string tuple_key2(const char *kind, int64_t a, int64_t b);
