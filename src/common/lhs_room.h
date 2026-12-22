// LighthouseSync: where the base stations' places come from (SteamVR's own lighthouse driver, or openhouse's room) and
// what the driver does with each, for the dashboard's Devices page. A fourth shared memory, "Local\LighthouseSyncRoom",
// so a dashboard and a driver from before it still read each other's others.
// The driver writes it under a seqlock (seq odd while writing), four times a second.
#pragma once
#include <stdint.h>

#define LHS_ROOM_NAME L"Local\\LighthouseSyncRoom"
#define LHS_ROOM_MAGIC 0x4D4F4F52u  // "ROOM"
#define LHS_ROOM_VERSION 1
#define LHS_ROOM_STATIONS 16

enum LhsRoomSource {
  LHS_ROOM_STEAMVR = 0,    // the devices SteamVR shows
  LHS_ROOM_OPENHOUSE = 1,  // openhouse's room (openhouse_room.h)
};

#pragma pack(push, 8)
struct LhsRoomStation {
  char serial[32];
  int32_t visible;  // openhouse: a device has seen it this session. SteamVR: always 1
  int32_t placed;   // its place is known
  int32_t used;     // 1: the alignment uses it
  int32_t origin;   // openhouse: the room's origin
  double sigma;     // m, how sure openhouse is of its place; < 0: not known (SteamVR doesn't say)
};

struct LhsRoom {
  uint32_t magic, version;
  volatile int32_t seq;
  int32_t source;       // LhsRoomSource
  double updated;       // driver clock (s)
  char room[64];        // openhouse's room id
  int32_t settled;      // 1: the stations hold still, so sightings count
  int32_t nst;
  int32_t levelled;     // openhouse: 1: it has found the room's level
  int32_t pad;
  double still_for;     // s the stations used have held still (openhouse)
  int64_t moves;        // times one of them moved since SteamVR started (openhouse)
  int64_t spot_unsettled;  // bright spots left out while the room settled (Sync::Spots)
  int64_t spot_steady;     // ... and lit too steadily for a 2.0 base station: lamps, glints, LEDs
  LhsRoomStation st[LHS_ROOM_STATIONS];
  char headset_fw[64];     // the headset's system version, from lhsyncd's hello; "" before one
};
#pragma pack(pop)
