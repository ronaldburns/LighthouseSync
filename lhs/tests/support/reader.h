// The camera readers that run on a Quest and on a Pico 4 (lhsight.c in headsets/quest/device and headsets/pico/device),
// built for this PC. On the headset Frida compiles them inside the process that has the cameras' pictures in memory; here
// the test writes those.
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif
extern uint64_t reader_clock;  // ns, the headset's clock: the test moves it on
struct reader {
  void (*set_bufs)(uint8_t *scratch, uint16_t *cells, int *lab, char *out, int thr);
  void (*reset_slots)(void);
  void (*set_header)(int on);  // Quest 1: a row of sensor data comes before each picture
  void (*add_slot)(uint8_t *p, int w, int h, int cam, int bytes);
  void (*prime)(void);
  int (*poll)(void);
  int (*idle_us)(void);
  int (*drain)(char *dst, int cap);
  unsigned state_size;
};
extern const struct reader quest_reader, pico_reader;
int reader_clock_gettime(int id, void *t);
void *reader_memcpy(void *to, const void *from, unsigned long n);
int reader_snprintf(char *to, unsigned long n, const char *format, ...);
#ifdef __cplusplus
}
#endif
