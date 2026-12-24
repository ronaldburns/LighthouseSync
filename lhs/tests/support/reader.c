#include "reader.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

uint64_t reader_clock = 1000000000ull;
int reader_clock_gettime(int id, void *t) {
  long *to = (long *)t;  // seconds, nanoseconds
  (void)id;
  to[0] = (long)(reader_clock / 1000000000ull);
  to[1] = (long)(reader_clock % 1000000000ull);
  return 0;
}
void *reader_memcpy(void *to, const void *from, unsigned long n) { return memcpy(to, from, n); }
int reader_snprintf(char *to, unsigned long n, const char *format, ...) {
  va_list ap;
  int length;
  va_start(ap, format);
  length = vsnprintf(to, n, format, ap);
  va_end(ap);
  return length;
}
