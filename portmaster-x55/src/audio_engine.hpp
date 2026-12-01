#pragma once

#include "types.hpp"
#include <atomic>
#include <mutex>
#include <string>

namespace neon85 {

class AudioEngine {
public:
  AudioEngine();
  ~AudioEngine();

  bool Init(const std::string& audioRootDir);
  void Shutdown();

  void SyncAmbientMusic(bool enabled, BackdropStyle style);
  void PlayUiTick();
  void PlayAlarmPreview(AlarmSoundId sound);
  void StartLoopingAlarm(AlarmSoundId sound);
  void StopAlarm();

  // Internal render callback invoked by miniaudio thread
  void RenderSamples(float* outStereo, uint32_t frameCount);

private:
  std::string FindCustomAudioFile(const std::string& subFolder, const std::string& key) const;
  void StartAmbientTrackLocked(BackdropStyle style);
  void StopCustomAmbientLocked();
  void StopCustomAlarmLocked();

  struct Impl;
  Impl* impl_ = nullptr;

  std::string audioRoot_;
  std::mutex mutex_;
  std::atomic<bool> initialized_{false};
  bool ambientEnabled_ = true;
  BackdropStyle currentBackdrop_ = BackdropStyle::Grid;

  // Procedural synth state
  float synthTime_ = 0.0f;
  float ambientGain_ = 0.0f;
  float ambientTargetGain_ = 0.0f;
  double phases_[8] = {};

  float tickEnv_ = 0.0f;
  float tickPhase_ = 0.0f;

  bool alarmActive_ = false;
  bool alarmLoop_ = false;
  AlarmSoundId alarmSound_ = AlarmSoundId::Outrun;
  float alarmClock_ = 0.0f;
  double alarmPhases_[4] = {};
};

} // namespace neon85
