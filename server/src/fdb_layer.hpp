// The FoundationDB layer (RFD66606-6003): the world's rows live in FDB under the
// tuple subspace ("tidepool"). Each tick's changed rows are set (or cleared) in
// ONE strict-serializable transaction, and the tick's frames go out only after
// that transaction commits.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct FDB_database;

class FdbLayer {
  public:
	// Selects the library's own maximum API version, starts the network thread
	// and opens the cluster file ("" = the default cluster file).
	bool open(const std::string &cluster_file);
	// Clear the subspace: each run starts a fresh world at tick 0.
	bool reset();
	// One tick's writes, then commit. Returns false (and logs) when the commit
	// fails after its retries; the transaction has a 1 s timeout.
	void set_player(uint32_t id, const uint8_t *row, size_t n);
	void set_name(uint32_t id, const std::string &name);
	void clear_player(uint32_t id);
	void set_tick(uint32_t tick, const uint8_t *row, size_t n);
	bool commit();
	size_t pending() const { return ops_.size(); }
	uint64_t commits = 0, failures = 0, rows = 0;
	double last_ms = 0;

  private:
	struct Op {
		bool clear;
		std::string key, val;
	};
	std::vector<Op> ops_;
	FDB_database *db_ = nullptr;
};

// The tuple encoding of ("tidepool", kind, id) and ("tidepool", kind).
std::string tuple_key(const char *kind, int64_t id = -1);
