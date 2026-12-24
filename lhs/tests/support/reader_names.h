// In front of a reader's source: names of its own, out of the way of Windows' and of the other reader's, and a clock the
// test moves. READER is their prefix.
#include "reader.h"
#define JOIN2(a, b) a##_##b
#define JOIN(a, b) JOIN2(a, b)
#define set_bufs JOIN(READER, set_bufs)
#define reset_slots JOIN(READER, reset_slots)
#define set_pairs JOIN(READER, set_pairs)
#define set_hdr JOIN(READER, set_hdr)
#define region_hash JOIN(READER, region_hash)
#define add_slot JOIN(READER, add_slot)
#define prime JOIN(READER, prime)
#define poll JOIN(READER, poll)
#define idle_us JOIN(READER, idle_us)
#define drain JOIN(READER, drain)
#define n_drop JOIN(READER, n_drop)
#define scan_ns JOIN(READER, scan_ns)
#define n_scan JOIN(READER, n_scan)
#define n_poll JOIN(READER, n_poll)
#define S JOIN(READER, S)
#define clock_gettime(id, t) reader_clock_gettime(id, t)
#define memcpy reader_memcpy
#define snprintf reader_snprintf
