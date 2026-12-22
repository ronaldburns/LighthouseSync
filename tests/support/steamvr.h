// A stand-in for SteamVR, as far as a driver can tell: devices with properties, settings, and the function every driver
// sends its poses to. The real one isn't needed, and isn't touched if it runs.
#pragma once
#include <string.h>

#include <functional>
#include <map>
#include <string>
#include <vector>

#include "openvr_driver.h"

class SteamVR : public vr::IVRDriverContext {
 public:
  struct Device {
    std::map<int, std::string> text;  // property -> value
    std::map<int, int32_t> number;
  };
  std::vector<Device> devices;
  std::map<std::string, bool> switches;  // settings; any other isn't set
  std::function<void(uint32_t device, const vr::DriverPose_t &pose)> on_pose;  // what SteamVR ends up with

  // a driver reports where its device is. Through the interface, as they all do: that's where the hook is
  void Report(uint32_t device, const vr::DriverPose_t &pose) {
    vr::IVRServerDriverHost *host = &host_;
    host->TrackedDevicePoseUpdated(device, pose, sizeof pose);
  }

  void *GetGenericInterface(const char *name, vr::EVRInitError *error) override {
    if (error) *error = vr::VRInitError_None;
    if (!strcmp(name, vr::IVRServerDriverHost_Version)) return &host_;
    if (!strcmp(name, vr::IVRProperties_Version)) return &properties_;
    if (!strcmp(name, vr::IVRSettings_Version)) return &settings_;
    if (!strcmp(name, vr::IVRDriverLog_Version)) return &log_;
    if (!strcmp(name, vr::IVRDriverManager_Version)) return &manager_;
    if (!strcmp(name, vr::IVRResources_Version)) return &resources_;
    if (error) *error = vr::VRInitError_Init_InterfaceNotFound;
    return nullptr;
  }
  vr::DriverHandle_t GetDriverHandle() override { return 1; }

 private:
  struct Host : vr::IVRServerDriverHost {
    SteamVR &vr;
    explicit Host(SteamVR &v) : vr(v) {}
    __declspec(noinline) void TrackedDevicePoseUpdated(uint32_t device, const vr::DriverPose_t &pose, uint32_t) override {
      if (vr.on_pose) vr.on_pose(device, pose);
    }
    bool TrackedDeviceAdded(const char *, vr::ETrackedDeviceClass, vr::ITrackedDeviceServerDriver *) override { return true; }
    void VsyncEvent(double) override {}
    void VendorSpecificEvent(uint32_t, vr::EVREventType, const vr::VREvent_Data_t &, double) override {}
    bool IsExiting() override { return true; }  // so the driver doesn't start the dashboard
    bool PollNextEvent(vr::VREvent_t *, uint32_t) override { return false; }
    void GetRawTrackedDevicePoses(float, vr::TrackedDevicePose_t *, uint32_t) override {}
    void RequestRestart(const char *, const char *, const char *, const char *) override {}
    uint32_t GetFrameTimings(vr::Compositor_FrameTiming *, uint32_t) override { return 0; }
    void SetDisplayEyeToHead(uint32_t, const vr::HmdMatrix34_t &, const vr::HmdMatrix34_t &) override {}
    void SetDisplayProjectionRaw(uint32_t, const vr::HmdRect2_t &, const vr::HmdRect2_t &) override {}
    void SetRecommendedRenderTargetSize(uint32_t, uint32_t, uint32_t) override {}
  };

  struct Properties : vr::IVRProperties {
    SteamVR &vr;
    explicit Properties(SteamVR &v) : vr(v) {}
    vr::ETrackedPropertyError ReadPropertyBatch(vr::PropertyContainerHandle_t c, vr::PropertyRead_t *batch, uint32_t n) override {
      const Device &d = vr.devices[(size_t)c - 1];
      for (uint32_t i = 0; i < n; i++) {
        vr::PropertyRead_t &r = batch[i];
        r.eError = vr::TrackedProp_UnknownProperty;
        r.unRequiredBufferSize = 0;
        if (auto s = d.text.find(r.prop); s != d.text.end()) Give(r, vr::k_unStringPropertyTag, s->second.c_str(), (uint32_t)s->second.size() + 1);
        if (auto v = d.number.find(r.prop); v != d.number.end()) Give(r, vr::k_unInt32PropertyTag, &v->second, sizeof v->second);
      }
      return vr::TrackedProp_Success;
    }
    static void Give(vr::PropertyRead_t &r, vr::PropertyTypeTag_t tag, const void *value, uint32_t size) {
      r.unTag = tag;
      r.unRequiredBufferSize = size;
      r.eError = size <= r.unBufferSize ? vr::TrackedProp_Success : vr::TrackedProp_BufferTooSmall;
      if (size <= r.unBufferSize) memcpy(r.pvBuffer, value, size);
    }
    vr::ETrackedPropertyError WritePropertyBatch(vr::PropertyContainerHandle_t, vr::PropertyWrite_t *, uint32_t) override { return vr::TrackedProp_Success; }
    const char *GetPropErrorNameFromEnum(vr::ETrackedPropertyError) override { return ""; }
    vr::PropertyContainerHandle_t TrackedDeviceToPropertyContainer(vr::TrackedDeviceIndex_t i) override {
      return i < vr.devices.size() ? i + 1 : vr::k_ulInvalidPropertyContainer;
    }
  };

  struct Settings : vr::IVRSettings {
    SteamVR &vr;
    explicit Settings(SteamVR &v) : vr(v) {}
    static void Unset(vr::EVRSettingsError *e) { if (e) *e = vr::VRSettingsError_UnsetSettingHasNoDefault; }
    bool GetBool(const char *, const char *key, vr::EVRSettingsError *e) override {
      const auto s = vr.switches.find(key);
      if (s == vr.switches.end()) return Unset(e), false;
      if (e) *e = vr::VRSettingsError_None;
      return s->second;
    }
    int32_t GetInt32(const char *, const char *, vr::EVRSettingsError *e) override { return Unset(e), 0; }
    float GetFloat(const char *, const char *, vr::EVRSettingsError *e) override { return Unset(e), 0.f; }
    void GetString(const char *, const char *, char *value, uint32_t size, vr::EVRSettingsError *e) override {
      if (size) *value = 0;
      Unset(e);
    }
    const char *GetSettingsErrorNameFromEnum(vr::EVRSettingsError) override { return ""; }
    void SetBool(const char *, const char *, bool, vr::EVRSettingsError *) override {}
    void SetInt32(const char *, const char *, int32_t, vr::EVRSettingsError *) override {}
    void SetFloat(const char *, const char *, float, vr::EVRSettingsError *) override {}
    void SetString(const char *, const char *, const char *, vr::EVRSettingsError *) override {}
    void RemoveSection(const char *, vr::EVRSettingsError *) override {}
    void RemoveKeyInSection(const char *, const char *, vr::EVRSettingsError *) override {}
  };

  struct DriverLog : vr::IVRDriverLog {
    void Log(const char *) override {}
  };
  struct Manager : vr::IVRDriverManager {
    uint32_t GetDriverCount() const override { return 0; }
    uint32_t GetDriverName(vr::DriverId_t, char *, uint32_t) override { return 0; }
    vr::DriverHandle_t GetDriverHandle(const char *) override { return 0; }
    bool IsEnabled(vr::DriverId_t) const override { return false; }
  };
  struct Resources : vr::IVRResources {
    uint32_t LoadSharedResource(const char *, char *, uint32_t) override { return 0; }
    uint32_t GetResourceFullPath(const char *, const char *, char *, uint32_t) override { return 0; }
  };

  Host host_{*this};
  Properties properties_{*this};
  Settings settings_{*this};
  DriverLog log_;
  Manager manager_;
  Resources resources_;
};
