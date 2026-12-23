// The camera reader that runs on a Quest or a Pico (magisk/src/lhsight.c), built for this PC. On the headset Frida
// compiles it inside the process that has the cameras' pictures in memory; here the test writes those.
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif
extern uint64_t reader_clock;  // ns, the headset's clock: the test moves it on
void reader_set_bufs(uint8_t *scratch, uint16_t *cells, int *lab, char *out, int thr);
void reader_reset_slots(void);
void reader_set_pairs(int on);
void reader_set_hdr(int on);
void reader_add_slot(uint8_t *p, int w, int h, int cam, int bpp);
void reader_prime(void);
int reader_poll(void);
int reader_idle_us(void);
int reader_drain(char *dst, int cap);
unsigned reader_state_size(void);
#ifdef __cplusplus
}
#endif
