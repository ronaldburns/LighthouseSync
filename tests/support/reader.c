#include "reader.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

// its own names, out of the way of Windows' and with a clock the test moves
#define set_bufs reader_set_bufs
#define reset_slots reader_reset_slots
#define set_pairs reader_set_pairs
#define set_hdr reader_set_hdr
#define region_hash reader_region_hash
#define add_slot reader_add_slot
#define prime reader_prime
#define poll reader_poll
#define idle_us reader_idle_us
#define drain reader_drain
#define n_drop reader_n_drop
#define scan_ns reader_scan_ns
#define n_scan reader_n_scan
#define n_poll reader_n_poll
#define clock_gettime reader_clock_gettime
#define memcpy reader_memcpy
#define snprintf reader_snprintf
#include "../../magisk/src/lhsight.c"
#undef memcpy
#undef snprintf

struct st S;
uint64_t reader_clock = 1000000000ull;
int reader_clock_gettime(int id, struct ts *t) {
  (void)id;
  t->s = (long)(reader_clock / 1000000000ull);
  t->ns = (long)(reader_clock % 1000000000ull);
  return 0;
}
void *reader_memcpy(void *to, const void *from, unsigned long n) { return memcpy(to, from, n); }
int reader_snprintf(char *to, unsigned long n, const char *format, ...) {
  va_list ap;
  va_start(ap, format);
  int length = vsnprintf(to, n, format, ap);
  va_end(ap);
  return length;
}
unsigned reader_state_size(void) { return (unsigned)sizeof(struct st); }
