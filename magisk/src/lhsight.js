'use strict';
// lhsight: stream bright spots from the side tracking cameras (see lhsight.c). Runs inside the
// sensors HAL; reads only. Lines go to stdout via console.log:  F ... (frames)  T ... (heartbeat)
// QuestLHSync: lhsyncd runs this with frida-inject while a PC listens, and stops it after (MAX_MS 0: no limit)
var MAX_MS = parseInt("@DUR@");
// The headset's global-shutter cameras from its calibration file, "id:width:height:scan,..." (lhsyncd fills it in).
// scan 1: read this one. lhsyncd picks the side cameras (OV7251, 640x480): on the Quest Pro the front pair (OG01A,
// 1280x1024) never caught a base station, only other lights, and cost three quarters of the scan time. The Quest 3
// has the same four sensors. Left unfilled (a hand run): the Quest Pro's.
// Optional fields after scan: bytes per pixel (2: 16-bit words, the Pico 4) and the buffer's size in bytes.
var CAMS_SPEC = "@CAMS@";
// 1: the Pico 4: its rings, and the brighter frame of each pair scanned
var PAIRS = parseInt("@PAIRS@", 10) === 1 ? 1 : 0;
var CAMS = (CAMS_SPEC.charAt(0) === "@" ? "0:1280:1024:0,1:1280:1024:0,2:640:480:1,3:640:480:1" : CAMS_SPEC)
  .split(",").filter(function (e) { return e.length; }).map(function (e) {
    var f = e.split(":").map(function (v) { return parseInt(v, 10); });
    return { id: f[0], w: f[1], h: f[2], scan: f[3] === 1, bpp: f[4] === 2 ? 2 : 1, size: f[5] > 0 ? f[5] : 0 };
  }).filter(function (c) { return c.id >= 0 && c.id < 16 && c.w > 0 && c.h > 0; });
var SCAN = CAMS.filter(function (c) { return c.scan; });
var MAXW = Math.max.apply(null, SCAN.map(function (c) { return c.w; }).concat([16]));
var MAXH = Math.max.apply(null, SCAN.map(function (c) { return c.h; }).concat([16]));
var MONTEREY = "@DEVICE@".indexOf("monterey") === 0;
// How the camera buffers are named: "/dmabuf:dmabuf12" on a Quest Pro and later, "anon_inode:dmabuf12" on a Pico 4, and
// "anon_inode:dmabuf" on a Quest 1, whose buffers go by their addresses
var DMABUF = MONTEREY ? /^([0-9a-f]+)-([0-9a-f]+)\s+rw-s.*(?:\/dmabuf(?::dmabuf(\d+))?|anon_inode:dmabuf)/
           : PAIRS ? /^([0-9a-f]+)-([0-9a-f]+)\s+rw-s.*(?:\/dmabuf(?::dmabuf(\d+))?|anon_inode:dmabuf(\d+))/
           : /^([0-9a-f]+)-([0-9a-f]+)\s+rw-s.*\/dmabuf(?::dmabuf(\d+))?/;
var HDR_ROWS = MONTEREY ? 1 : 0;
var l = Process.getModuleByName("libc.so"), g = function (n) { return l.getExportByName(n); };
var fopen = new NativeFunction(g("fopen"), "pointer", ["pointer", "pointer"]);
var fgets = new NativeFunction(g("fgets"), "pointer", ["pointer", "int", "pointer"]);
var fclose = new NativeFunction(g("fclose"), "int", ["pointer"]);
var usleep = new NativeFunction(g("usleep"), "int", ["uint"]);
var clock_gettime = new NativeFunction(g("clock_gettime"), "int", ["int", "pointer"]);
// Keep every Memory.alloc in a global: JS GC frees unreferenced allocations under the C code.
var stateBuf = Memory.alloc(16384);
var cm = new CModule(`@CSRC@`, { clock_gettime: g("clock_gettime"), memcpy: g("memcpy"), snprintf: g("snprintf"), S: stateBuf });
var F = function (n, r, a) { return new NativeFunction(cm[n], r, a); };
var add_slot = F("add_slot", "void", ["pointer", "int", "int", "int", "int"]);
var set_pairs = F("set_pairs", "void", ["int"]);
var set_bufs = F("set_bufs", "void", ["pointer", "pointer", "pointer", "pointer", "int"]);
var prime = F("prime", "void", []), poll = F("poll", "int", []), reset_slots = F("reset_slots", "void", []);
var drain = F("drain", "int", ["pointer", "int"]);
var n_drop = F("n_drop", "uint", []), scan_ns = F("scan_ns", "uint64", []), n_scan = F("n_scan", "uint", []);
var n_poll = F("n_poll", "uint", []), idle_us = F("idle_us", "int", []);
var set_hdr = F("set_hdr", "void", ["int"]), region_hash = F("region_hash", "uint", ["pointer", "uint"]);
var scratchBuf = Memory.alloc(MAXW * MAXH * 2), cellBuf = Memory.alloc((MAXW >> 4) * (MAXH >> 4) * 2);
var labBuf = Memory.alloc((MAXW >> 4) * (MAXH >> 4) * 4);
var outBuf = Memory.alloc(1 << 20), drainBuf = Memory.alloc(1 << 16), tsBuf = Memory.alloc(16);
set_bufs(scratchBuf, cellBuf, labBuf, outBuf, 64);
set_pairs(PAIRS);
set_hdr(HDR_ROWS);
var PAGE = 4096;
function bufSize(c) { return c.size || Math.ceil(c.w * (c.h + HDR_ROWS) * c.bpp / PAGE) * PAGE; }  // one frame, whole pages
// Quest 1: the HAL maps each camera buffer twice while streaming. Pair mappings by content
// and keep the higher one which persists when the cameras stop
function distinct(regs) {
  var root = regs.map(function (r, i) { return i; });
  var find = function (i) { while (root[i] !== i) i = root[i]; return i; };
  for (var look = 0; look < 3; look++) {
    if (look) usleep(30000);
    var first = {};
    regs.forEach(function (r, i) {
      var h = region_hash(ptr(r.a), r.size);
      if (!h) return;  // unwritten buffers all match
      if (first[h] === undefined) first[h] = i;
      else root[find(i)] = find(first[h]);
    });
  }
  var keep = {};
  regs.forEach(function (r, i) {
    var k = find(i);
    if (keep[k] === undefined || r.a > regs[keep[k]].a) keep[k] = i;
  });
  var out = Object.keys(keep).map(function (k) { return regs[keep[k]]; });
  if (out.length < regs.length) console.log("I " + (regs.length - out.length) + " camera buffers mapped twice");
  return out;
}
var mapsBuf = Memory.alloc(512);
function readMaps() {  // the shared buffers this process has mapped
  var fp = fopen(Memory.allocUtf8String("/proc/self/maps"), Memory.allocUtf8String("r")), all = [];
  while (!fgets(mapsBuf, 512, fp).isNull()) {
    var m = DMABUF.exec(mapsBuf.readCString());
    if (!m) continue;
    var a = parseInt(m[1], 16), b = parseInt(m[2], 16), id = m[3] !== undefined ? m[3] : m[4];
    all.push({ a: a, size: b - a, id: id === undefined ? -1 : parseInt(id, 10) });
  }
  fclose(fp);
  return all;
}
// The Pico 4 frees its camera rings while it doesn't track and allocates new ones, buffer by buffer, when it does again.
// Rings caught half allocated would hand cameras each other's buffers (6 of 8 each: the first camera takes some of the
// second's), so in PAIRS mode a search counts only when two looks a quarter second apart agree, and a ring never has
// fewer buffers than it had before. Its warnings are logged only when they change (it looks every few seconds).
var knownPer = {}, lastReport = "";
function same(x, y) {
  if (x.length !== y.length) return false;
  for (var i = 0; i < x.length; i++) if (x[i].a !== y[i].a || x[i].id !== y[i].id) return false;
  return true;
}
function discover() {
  reset_slots();
  var all = readMaps(), lines = [];
  var say = function (l) { if (PAIRS) lines.push(l); else console.log(l); };
  if (PAIRS) {
    usleep(250000);
    var again = readMaps();
    if (!same(all, again)) {
      say("W camera buffers still changing (" + all.length + " -> " + again.length + " mapped): looking again shortly");
      report(lines);
      prime();
      return 0;
    }
  }
  // Each camera has a ring of frame buffers. The HAL allocates the rings in turn, lowest camera id first: the dmabuf
  // names count up in that order. Their addresses usually run the other way, but not always (one Quest Pro boot had
  // two of camera 2's buffers mapped above the front cameras'), so addresses are only the fallback. Cameras of the
  // same size share the buffers of that size equally (the Quest Pro: 10 each).
  var sizes = {}, n = 0, got = [];
  CAMS.forEach(function (c) { (sizes[bufSize(c)] = sizes[bufSize(c)] || []).push(c); });
  Object.keys(sizes).forEach(function (sz) {
    var cams = sizes[sz].sort(function (x, y) { return x.id - y.id; });
    var regs = all.filter(function (r) { return r.size === +sz; });
    if (MONTEREY) regs = distinct(regs);
    var ids = cams.map(function (c) { return c.id; }).join("+");
    if (!regs.length || regs.length % cams.length) {
      say("W cameras " + ids + " (" + cams[0].w + "x" + cams[0].h + "): " + regs.length + " buffers, not " +
          cams.length + " equal rings");
      return;
    }
    var per = regs.length / cams.length, byName = regs.every(function (r) { return r.id >= 0; });
    if (PAIRS && knownPer[sz] && per < knownPer[sz]) {
      say("W cameras " + ids + ": " + per + " buffers each, " + knownPer[sz] + " before: still being allocated");
      return;
    }
    if (PAIRS) knownPer[sz] = Math.max(knownPer[sz] || 0, per);
    if (byName) regs.sort(function (x, y) { return x.id - y.id; });
    else {
      say("W cameras " + ids + ": buffers not named in allocation order, mapping them by address");
      regs.sort(function (x, y) { return y.a - x.a; });
    }
    regs.forEach(function (r, k) {
      var c = cams[Math.floor(k / per)];
      if (c.scan) { add_slot(ptr(r.a).add(c.w * HDR_ROWS), c.w, c.h, c.id, c.bpp); n++; }
    });
    cams.forEach(function (c) { if (c.scan) got.push(c.id + ":" + per); });
  });
  if (!n) {  // what the HAL has instead: what a new headset or OS build needs looked at
    var hist = {};
    all.forEach(function (r) { hist[r.size] = (hist[r.size] || 0) + 1; });
    say("W no camera buffers found; dmabuf sizes here: " + (Object.keys(hist).map(function (s) {
      return "0x" + (+s).toString(16) + "x" + hist[s];
    }).join(" ") || "none"));
  } else say("I cameras " + got.join(" "));
  report(lines);
  prime();
  return n;
}
function report(lines) {  // PAIRS mode: a search's lines, only when they differ from the last search's
  var r = lines.join("\n");
  if (r && r !== lastReport) console.log(r);
  lastReport = r;
}
function mono_us() { clock_gettime(1, tsBuf); return tsBuf.readS64().toNumber() * 1e6 + Math.floor(tsBuf.add(8).readS64().toNumber() / 1000); }
var pending = "";
function flush() {
  for (;;) {
    var n = drain(drainBuf, 65536);
    if (n <= 0) break;
    pending += drainBuf.readUtf8String(n);
  }
  var cut = pending.lastIndexOf("\n");
  if (cut >= 0) { console.log(pending.slice(0, cut)); pending = pending.slice(cut + 1); }
}
var slots = discover();
console.log("I slots " + slots + " max_ms " + MAX_MS);
var t0 = Date.now(), lastBeat = 0, faults = 0, lastFrame = Date.now(), lastLook = Date.now();
// The Pico 4 frees its camera rings while it doesn't track (taken off, asleep) and allocates new ones when it does
// again: with no slots, or no frame for a while, look again every few seconds
var RELOOK_MS = 3000;
function step() {
  var budget = Date.now() + 20;
  while (Date.now() < budget) {
    try { if (poll() > 0) lastFrame = Date.now(); }
    catch (e) { faults++; usleep(200000); slots = discover(); lastFrame = lastLook = Date.now(); console.log("W fault " + e.message + " -> " + slots + " slots"); }
    var now = Date.now();
    if (PAIRS && now - lastLook > RELOOK_MS && (slots === 0 || now - lastFrame > RELOOK_MS)) {
      lastLook = now;
      var was = slots;
      slots = discover();
      if (slots !== was) console.log("I cameras looked for again: " + slots + " slots");
    }
    usleep(Math.max(1000, idle_us()));
  }
  flush();
  if (Date.now() - lastBeat >= 1000) {
    lastBeat = Date.now();
    var ns = n_scan();
    console.log("T " + mono_us() + " scans " + ns + " scan_us " + (scan_ns().valueOf() / 1e3 / Math.max(1, ns)).toFixed(0) + " drops " + n_drop() + " faults " + faults + " polls " + n_poll());
  }
  if (!MAX_MS || Date.now() - t0 < MAX_MS) setImmediate(step);
  else console.log("I done");
}
setImmediate(step);
