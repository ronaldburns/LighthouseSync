#define READER pico
#include "reader_names.h"
#include "headsets/pico/device/lhsight.c"

struct st S;
static void no_header(int on) { (void)on, set_pairs(1); }  // it reads the brighter picture of each pair
const struct reader pico_reader = {set_bufs, reset_slots, no_header, add_slot, prime, poll, idle_us, drain, sizeof(struct st)};
