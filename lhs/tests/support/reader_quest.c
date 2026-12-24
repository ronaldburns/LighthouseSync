#define READER quest
#include "reader_names.h"
#include "headsets/quest/device/lhsight.c"

struct st S;
static void add(uint8_t *p, int w, int h, int cam, int bytes) { (void)bytes, add_slot(p, w, h, cam); }
const struct reader quest_reader = {set_bufs, reset_slots, set_hdr, add, prime, poll, idle_us, drain, sizeof(struct st)};
