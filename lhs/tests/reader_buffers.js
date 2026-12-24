// How the camera readers (lhsight.js in headsets/quest/device and headsets/pico/device) find each camera's pictures in the memory of the process it runs in.
// Frida runs it on a headset. Here Node.js does, with a made-up headset in place of Frida and Android:
//   node lhs/tests/reader_buffers.js
'use strict';
const fs = require('fs'), path = require('path'), vm = require('vm');

let failed = 0;
function check(ok, what) {
  console.log((ok ? 'ok     ' : 'FAILED ') + what);
  if (!ok) failed++;
}

const script = (headset) => fs.readFileSync(path.join(__dirname, '..', '..', 'headsets', headset, 'device', 'lhsight.js'), 'utf8');
const QUEST = script('quest'), PICO = script('pico');

// headset: { cameras: "id:w:h:scan...", device, pairs, maps(now): lines of /proc/self/maps, holds(address): what's in that
// buffer (two addresses of one buffer hold the same) }. Runs the script for so many seconds of made-up time.
// Gives what it logged, and the cameras' buffers as the reader has them, by time
function run(headset, seconds) {
  let now = 1000000, slots = [], next = null;
  const log = [], history = [];
  const pointer = (at) => ({ at, isNull: () => at === 0, add: (n) => pointer(at + n) });
  const native = {
    fopen: () => { const lines = headset.maps((now - 1000000) / 1000); return { lines: lines.slice() }; },
    fgets: (buffer, n, file) => { if (!file.lines.length) return pointer(0); buffer.text = file.lines.shift() + '\n'; return pointer(1); },
    fclose: () => 0,
    usleep: (us) => { now += us / 1000; return 0; },
    clock_gettime: () => 0,
    reset_slots: () => { slots = []; },
    add_slot: (p, w, h, cam, bytes) => { slots.push({ at: p.at, w, h, cam, bytes: bytes || 1 }); },
    prime: () => { history.push({ s: (now - 1000000) / 1000, slots: slots.slice() }); },
    region_hash: (p) => headset.holds(p.at),
    poll: () => (slots.length && headset.taking((now - 1000000) / 1000) ? 1 : 0),
    idle_us: () => 5000, drain: () => 0, n_drop: () => 0, n_scan: () => 0, n_poll: () => 0, scan_ns: () => 0,
    set_bufs: () => {}, set_pairs: () => {}, set_hdr: () => {},
  };
  const source = (headset.pairs ? PICO : QUEST).replace('@CSRC@', '').replace('@DUR@', '0').replace('@CAMS@', headset.cameras)
      .replace('@PAIRS@', headset.pairs ? '1' : '@PAIRS@').replace('@DEVICE@', headset.device);
  vm.runInNewContext(source, {
    Process: { getModuleByName: () => ({ getExportByName: (n) => n }) },
    NativeFunction: function (name) { return native[name]; },
    CModule: function () { return new Proxy({}, { get: (_, name) => name }); },
    Memory: { alloc: () => ({ readCString() { return this.text; }, add() { return this; }, readS64: () => ({ toNumber: () => 0 }) }), allocUtf8String: (s) => s },
    ptr: pointer, console: { log: (line) => log.push(line) }, setImmediate: (f) => { next = f; }, Date: { now: () => now },
  });
  while (next && now < 1000000 + seconds * 1000) { const f = next; next = null; f(); }
  return { log, history, slots };
}

// a camera's buffers in order, as "2: a b c"
const rings = (slots) => {
  const by = {};
  for (const s of slots) (by[s.cam] = by[s.cam] || []).push(s.at);
  return by;
};
const same = (a, b) => JSON.stringify(a) === JSON.stringify(b);
const line = (at, size, name) => `${at.toString(16)}-${(at + size).toString(16)} rw-s 00000000 00:0c 1234   ${name}`;
const always = () => true;
const other = [line(0x100000, 0x5000, '/dmabuf:dmabuf3'), '7f0000-7f1000 r-xp 00000000 fd:00 12 /system/lib64/libc.so'];

// Quest Pro: rings of 10, the front cameras' bigger. The names count up in the order the cameras have; the addresses don't
{
  const size = 640 * 480, maps = [], want = { 2: [], 3: [] };
  for (let i = 0; i < 20; i++) maps.push(line(0x8000000 + i * 0x200000, 1280 * 1024, `/dmabuf:dmabuf${10 + i}`));
  for (let i = 0; i < 20; i++) {
    const at = 0x20000000 - i * 0x100000 + (i === 4 ? 0x9000000 : 0);
    maps.push(line(at, size, `/dmabuf:dmabuf${30 + i}`));
    want[i < 10 ? 2 : 3].push(at);
  }
  maps.sort();
  const r = run({ cameras: '0:1280:1024:0,1:1280:1024:0,2:640:480:1,3:640:480:1', device: 'seacliff', maps: () => maps.concat(other), taking: always }, 3);
  check(same(rings(r.slots), want), 'Quest Pro: each side camera has its own 10 buffers, whatever their addresses');
  check(r.slots.every((s) => s.bytes === 1 && s.w === 640 && s.h === 480), '...8-bit pictures of 640 x 480');
  check(r.log.includes('I slots 20 max_ms 0') && !r.log.some((l) => l[0] === 'W'), '...without a warning');
}

// Quest 1: four cameras alike, no numbers in the names, an extra row, and every buffer there twice while it streams
{
  const size = Math.ceil(640 * 481 / 4096) * 4096, maps = [], what = {}, want = { 0: [], 1: [], 2: [], 3: [] };
  for (let i = 0; i < 32; i++) {
    const at = 0x40000000 - i * 0x100000, twice = 0x10000000 + i * 0x100000;
    maps.push(line(at, size, 'anon_inode:dmabuf'), line(twice, size, 'anon_inode:dmabuf'));
    what[at] = what[twice] = i + 1;
    want[i >> 3].push(at + 640);
  }
  const r = run({ cameras: '0:640:480:1,1:640:480:1,2:640:480:1,3:640:480:1', device: 'monterey', maps: () => maps.concat(other), holds: (at) => what[at], taking: always }, 3);
  check(same(rings(r.slots), want), 'Quest 1: 8 buffers for each of four cameras, none twice, and past the extra row');
  check(r.log.some((l) => l.includes('32 camera buffers mapped twice')), '...and it says so');
}

// Pico 4: 16-bit pictures and a page, named another way. Taken off, it gives its buffers back, and gets new ones one by one
{
  const size = 640 * 480 * 2 + 4096, cameras = [0, 1, 2, 3].map((c) => `${c}:640:480:1:2:${size}`).join(',');
  const ring = (base, first, count) => Array.from({ length: count }, (_, i) => line(base - i * 0x100000, size, `anon_inode:dmabuf${first + i}`));
  const want = (base) => Object.fromEntries([0, 1, 2, 3].map((c) => [c, Array.from({ length: 8 }, (_, i) => base - (c * 8 + i) * 0x100000)]));
  const maps = (s) => (s < 10 ? ring(0x40000000, 100, 32) : s < 20 ? [] : s < 30 ? ring(0x60000000, 200, Math.min(32, Math.floor((s - 20) * 3.2))) : ring(0x60000000, 200, 32));
  const r = run({ cameras, device: 'PICOA8110', pairs: true, maps: (s) => maps(s).concat(other), taking: (s) => s < 10 || s > 30 }, 45);
  check(same(rings(r.history[0].slots), want(0x40000000)), 'Pico 4: 8 buffers for each of four cameras');
  check(r.slots.every((s) => s.bytes === 2), '...16-bit pictures');
  check(r.history.filter((h) => h.s > 13 && h.s < 29.5).every((h) => !h.slots.length), '...none while it sleeps, and none while they are still coming');
  check(same(rings(r.slots), want(0x60000000)), '...the new ones once it is awake again');
  check(r.log.filter((l) => l[0] === 'W').length < 12, '...without filling the log');
}

// something we don't know: it has to say what it saw, for whoever adds that headset
{
  const r = run({ cameras: '2:640:480:1,3:640:480:1', device: 'other', maps: () => other, taking: always }, 2);
  check(!r.slots.length && r.log.some((l) => l === 'W no camera buffers found; dmabuf sizes here: 0x5000x1'), 'Another headset: no buffers, and it says which sizes there are');
}
process.exit(failed ? 1 : 0);
