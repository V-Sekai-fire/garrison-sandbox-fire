// Compile guard: sim_fdb.hpp must build against the IFdb seam (no fdb_c link needed to compile the header; the
// behavioural test is tools/spike/sim_fdb_iface_test.cpp, which links the real driver's BlockTxn/tuple_key).
#include "sim_fdb.hpp"
void sim_fdb_compile_guard() {
	SimFdb d;
	IFdb &f = d;
	(void)f.read_version();
}
