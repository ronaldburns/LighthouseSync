// ServiceExtension: a build with parts of its own sees what the service sees, and gives it commands. A host sets it with
// Service::SetExtension before Start; LighthouseSync's dashboard is fed through one (lhs/driver).
#pragma once
#include <map>
#include <string>
#include <vector>

#include "core/engine/engine.h"
#include "core/room/station_snapshot.h"
#include "core/util/event.h"
#include "core/util/json.h"

namespace lhsync {

struct LinkStatus;
struct StatusInput;

class ServiceExtension {
 public:
  virtual ~ServiceExtension() = default;
  // The engine is ready; nothing feeds it yet.
  virtual void OnStart(Engine & /*engine*/, const std::string & /*data_dir*/) {}
  // The engine is about to go.
  virtual void OnStop() {}
  // true: the app starts with the host, before a headset is there. (Never with a headset tracked by base stations.)
  virtual bool AppWithHost() const { return false; }
  // Link thread: every line the headset part sends, and the rig a calibration payload gave.
  virtual void OnLine(double /*pc_recv*/, const std::string & /*line*/) {}
  // Any thread.
  virtual void OnEvent(double /*t*/, const std::string & /*text*/) {}
  // Worker thread. stations: as the service uses them, with device ids; serial_of: their serial numbers. 20 Hz.
  virtual void OnTick(double /*now*/, Engine & /*engine*/, const LinkStatus & /*link*/, const StationSnapshot & /*stations*/,
                      const std::map<std::string, std::string> & /*serial_of*/) {}
  // 4 Hz, with what the status message is made of.
  virtual void OnStatus(double /*now*/, const StatusInput & /*status*/) {}
  // Commands of the control protocol ({"cmd":"pause","on":true}), and what became of the one before.
  virtual bool TakeCommand(JVal & /*command*/) { return false; }
  virtual void OnReply(bool /*ok*/, const std::string & /*error*/) {}
};

}  // namespace lhsync
