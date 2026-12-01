#include "audio_engine.hpp"
#include "theme.hpp"

#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"

#include <algorithm>
#include <cmath>
#include <sys/stat.h>

namespace neon85 {

namespace {

constexpr double kTwoPi = 6.28318530717958647692;
constexpr float kSampleRate = 48000.0f;

bool FileExists(const std::string& p) {
  struct stat st {};
  return stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

void GetBackdropChord(BackdropStyle style, int bar, float outFreqs[4]) {
  static const float kGrid[4][4] = {
      {220.0f, 261.63f, 329.63f, 392.0f},
      {174.61f, 220.0f, 261.63f, 329.63f},
      {130.81f, 196.0f, 261.63f, 329.63f},
      {196.0f, 246.94f, 293.66f, 392.0f},
  };
  static const float kAurora[4][4] = {
      {164.81f, 246.94f, 311.13f, 369.99f},
      {185.00f, 246.94f, 329.63f, 415.30f},
      {138.59f, 207.65f, 246.94f, 329.63f},
      {220.00f, 277.18f, 329.63f, 415.30f},
  };
  static const float kDream[4][4] = {
      {174.61f, 220.00f, 293.66f, 392.0f},
      {196.00f, 246.94f, 329.63f, 440.0f},
      {146.83f, 220.00f, 261.63f, 329.63f},
      {130.81f, 196.00f, 246.94f, 329.63f},
  };

  int b = ((bar % 4) + 4) % 4;
  const float (*table)[4] = kDream;
  if (style == BackdropStyle::Grid || style == BackdropStyle::Highway || style == BackdropStyle::Tunnel) {
    table = kGrid;
  } else if (style == BackdropStyle::Aurora || style == BackdropStyle::Warp || style == BackdropStyle::Void) {
    table = kAurora;
  }
  for (int i = 0; i < 4; ++i) outFreqs[i] = table[b][i];
}

void MiniaudioDataCallback(ma_device* pDevice, void* pOutput, const void* /*pInput*/, ma_uint32 frameCount) {
  auto* engine = static_cast<AudioEngine*>(pDevice->pUserData);
  if (engine && pOutput) {
    engine->RenderSamples(static_cast<float*>(pOutput), frameCount);
  }
}

} // namespace

struct AudioEngine::Impl {
  ma_device device{};
  ma_decoder ambientDecoder{};
  bool ambientDecoderValid = false;
  ma_decoder alarmDecoder{};
  bool alarmDecoderValid = false;
  bool deviceValid = false;
};

AudioEngine::AudioEngine() : impl_(new Impl()) {}

AudioEngine::~AudioEngine() {
  Shutdown();
  delete impl_;
  impl_ = nullptr;
}

bool AudioEngine::Init(const std::string& audioRootDir) {
  audioRoot_ = audioRootDir;
  ma_device_config cfg = ma_device_config_init(ma_device_type_playback);
  cfg.playback.format = ma_format_f32;
  cfg.playback.channels = 2;
  cfg.sampleRate = static_cast<ma_uint32>(kSampleRate);
  cfg.dataCallback = MiniaudioDataCallback;
  cfg.pUserData = this;

  if (ma_device_init(nullptr, &cfg, &impl_->device) != MA_SUCCESS) {
    return false;
  }
  impl_->deviceValid = true;
  if (ma_device_start(&impl_->device) != MA_SUCCESS) {
    ma_device_uninit(&impl_->device);
    impl_->deviceValid = false;
    return false;
  }
  initialized_.store(true);
  return true;
}

void AudioEngine::Shutdown() {
  if (!initialized_.exchange(false)) return;
  if (impl_->deviceValid) {
    ma_device_uninit(&impl_->device);
    impl_->deviceValid = false;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  StopCustomAmbientLocked();
  StopCustomAlarmLocked();
}

std::string AudioEngine::FindCustomAudioFile(const std::string& subFolder, const std::string& key) const {
  static const char* kExts[4] = {".mp3", ".ogg", ".wav", ".flac"};
  for (const char* ext : kExts) {
    std::string candidate = audioRoot_ + "/" + subFolder + "/" + key + ext;
    if (FileExists(candidate)) return candidate;
  }
  return "";
}

void AudioEngine::StopCustomAmbientLocked() {
  if (impl_->ambientDecoderValid) {
    ma_decoder_uninit(&impl_->ambientDecoder);
    impl_->ambientDecoderValid = false;
  }
}

void AudioEngine::StopCustomAlarmLocked() {
  if (impl_->alarmDecoderValid) {
    ma_decoder_uninit(&impl_->alarmDecoder);
    impl_->alarmDecoderValid = false;
  }
}

void AudioEngine::StartAmbientTrackLocked(BackdropStyle style) {
  StopCustomAmbientLocked();
  const char* key = GetBackdropMeta(style).key;
  std::string path = FindCustomAudioFile("music", key);
  if (!path.empty()) {
    ma_decoder_config decCfg = ma_decoder_config_init(ma_format_f32, 2, static_cast<ma_uint32>(kSampleRate));
    if (ma_decoder_init_file(path.c_str(), &decCfg, &impl_->ambientDecoder) == MA_SUCCESS) {
      impl_->ambientDecoderValid = true;
    }
  }
}

void AudioEngine::SyncAmbientMusic(bool enabled, BackdropStyle style) {
  std::lock_guard<std::mutex> lock(mutex_);
  bool changed = (style != currentBackdrop_) || (enabled && !ambientEnabled_);
  ambientEnabled_ = enabled;
  currentBackdrop_ = style;
  ambientTargetGain_ = enabled ? 1.0f : 0.0f;
  if (enabled && changed) {
    StartAmbientTrackLocked(style);
  } else if (!enabled) {
    // Let gain smoothly fade down; decoder stops when gain reaches ~0
  }
}

void AudioEngine::PlayUiTick() {
  std::lock_guard<std::mutex> lock(mutex_);
  tickEnv_ = 1.0f;
  tickPhase_ = 0.0f;
}

void AudioEngine::PlayAlarmPreview(AlarmSoundId sound) {
  std::lock_guard<std::mutex> lock(mutex_);
  StopCustomAlarmLocked();
  alarmSound_ = sound;
  alarmLoop_ = false;
  alarmClock_ = 0.0f;
  alarmActive_ = true;
  std::string path = FindCustomAudioFile("alarms", GetAlarmSoundMeta(sound).key);
  if (!path.empty()) {
    ma_decoder_config decCfg = ma_decoder_config_init(ma_format_f32, 2, static_cast<ma_uint32>(kSampleRate));
    if (ma_decoder_init_file(path.c_str(), &decCfg, &impl_->alarmDecoder) == MA_SUCCESS) {
      impl_->alarmDecoderValid = true;
    }
  }
}

void AudioEngine::StartLoopingAlarm(AlarmSoundId sound) {
  std::lock_guard<std::mutex> lock(mutex_);
  StopCustomAlarmLocked();
  alarmSound_ = sound;
  alarmLoop_ = true;
  alarmClock_ = 0.0f;
  alarmActive_ = true;
  std::string path = FindCustomAudioFile("alarms", GetAlarmSoundMeta(sound).key);
  if (!path.empty()) {
    ma_decoder_config decCfg = ma_decoder_config_init(ma_format_f32, 2, static_cast<ma_uint32>(kSampleRate));
    if (ma_decoder_init_file(path.c_str(), &decCfg, &impl_->alarmDecoder) == MA_SUCCESS) {
      impl_->alarmDecoderValid = true;
    }
  }
}

void AudioEngine::StopAlarm() {
  std::lock_guard<std::mutex> lock(mutex_);
  alarmActive_ = false;
  alarmLoop_ = false;
  StopCustomAlarmLocked();
}

void AudioEngine::RenderSamples(float* outStereo, uint32_t frameCount) {
  std::lock_guard<std::mutex> lock(mutex_);
  const float dt = 1.0f / kSampleRate;
  uint32_t offset = 0;

  while (offset < frameCount) {
    uint32_t chunk = std::min<uint32_t>(frameCount - offset, 1024);

    float customBuf[2048];
    ma_uint64 customRead = 0;
    if (impl_->ambientDecoderValid && ambientGain_ > 0.001f) {
      ma_decoder_read_pcm_frames(&impl_->ambientDecoder, customBuf, chunk, &customRead);
      if (customRead < chunk) {
        ma_decoder_seek_to_pcm_frame(&impl_->ambientDecoder, 0);
        ma_uint64 rem = 0;
        ma_decoder_read_pcm_frames(&impl_->ambientDecoder, customBuf + customRead * 2, chunk - customRead, &rem);
        customRead += rem;
      }
    }

    float alarmBuf[2048];
    ma_uint64 alarmRead = 0;
    if (alarmActive_ && impl_->alarmDecoderValid) {
      ma_decoder_read_pcm_frames(&impl_->alarmDecoder, alarmBuf, chunk, &alarmRead);
      if (alarmRead < chunk) {
        if (alarmLoop_) {
          ma_decoder_seek_to_pcm_frame(&impl_->alarmDecoder, 0);
          ma_uint64 rem = 0;
          ma_decoder_read_pcm_frames(&impl_->alarmDecoder, alarmBuf + alarmRead * 2, chunk - alarmRead, &rem);
          alarmRead += rem;
        } else {
          alarmActive_ = false;
          StopCustomAlarmLocked();
        }
      }
    }

    for (uint32_t i = 0; i < chunk; ++i) {
      ambientGain_ += (ambientTargetGain_ - ambientGain_) * 0.00018f;
      if (!ambientEnabled_ && ambientGain_ < 0.0005f && impl_->ambientDecoderValid) {
        StopCustomAmbientLocked();
      }

      float l = 0.0f;
      float r = 0.0f;

      if (ambientGain_ > 0.001f) {
        if (impl_->ambientDecoderValid && i < customRead) {
          l += customBuf[i * 2] * 0.45f * ambientGain_;
          r += customBuf[i * 2 + 1] * 0.45f * ambientGain_;
        } else {
          synthTime_ += dt;
          float barPos = std::fmod(synthTime_, 4.5f) / 4.5f;
          int barIdx = static_cast<int>(synthTime_ / 4.5f);
          float env = std::sin(barPos * 3.14159265f);
          env = std::pow(std::max(0.0f, env), 0.45f);
          float freqs[4];
          GetBackdropChord(currentBackdrop_, barIdx, freqs);
          float pad = 0.0f;
          for (int c = 0; c < 4; ++c) {
            phases_[c] = std::fmod(phases_[c] + kTwoPi * freqs[c] * dt, kTwoPi);
            pad += static_cast<float>(std::sin(phases_[c])) * 0.045f;
          }
          phases_[4] = std::fmod(phases_[4] + kTwoPi * (freqs[0] * 0.5f) * dt, kTwoPi);
          pad += static_cast<float>(std::sin(phases_[4])) * 0.055f;
          float stereoOffset = 0.08f * std::sin(synthTime_ * 0.7f);
          l += pad * env * (1.0f - stereoOffset) * ambientGain_;
          r += pad * env * (1.0f + stereoOffset) * ambientGain_;
        }
      }

      if (tickEnv_ > 0.001f) {
        float f = 640.0f + (1.0f - tickEnv_) * 320.0f;
        tickPhase_ += static_cast<float>(kTwoPi) * f * dt;
        float s = std::sin(tickPhase_) * 0.08f * tickEnv_;
        l += s;
        r += s;
        tickEnv_ *= 0.9985f;
      }

      if (alarmActive_) {
        if (impl_->alarmDecoderValid && i < alarmRead) {
          l += alarmBuf[i * 2] * 0.80f;
          r += alarmBuf[i * 2 + 1] * 0.80f;
        } else if (!impl_->alarmDecoderValid) {
          alarmClock_ += dt;
          float phraseDur = (alarmSound_ == AlarmSoundId::Midnight) ? 1.5f : 1.1f;
          if (!alarmLoop_ && alarmClock_ > phraseDur) {
            alarmActive_ = false;
          } else {
            float t = std::fmod(alarmClock_, phraseDur);
            float sig = 0.0f;
            if (alarmSound_ == AlarmSoundId::Quartz) {
              int pulse = static_cast<int>(t / 0.14f);
              float local = std::fmod(t, 0.14f);
              if (pulse < 4 && local < 0.07f) {
                alarmPhases_[0] = std::fmod(alarmPhases_[0] + kTwoPi * 2048.0 * dt, kTwoPi);
                sig = (std::sin(alarmPhases_[0]) > 0.0 ? 1.0f : -1.0f) * 0.09f;
              }
            } else {
              static const float kNotes[5] = {440.0f, 523.25f, 659.25f, 783.99f, 880.0f};
              int step = std::min(4, static_cast<int>(t / 0.13f));
              float env = std::max(0.0f, 1.0f - std::fmod(t, 0.13f) / 0.13f);
              float freq = (alarmSound_ == AlarmSoundId::Crystal) ? kNotes[step] * 2.0f : kNotes[step];
              alarmPhases_[0] = std::fmod(alarmPhases_[0] + kTwoPi * freq * dt, kTwoPi);
              sig = static_cast<float>(std::sin(alarmPhases_[0])) * 0.14f * env;
            }
            l += sig;
            r += sig;
          }
        }
      }

      uint32_t outIdx = (offset + i) * 2;
      outStereo[outIdx] = std::clamp(l, -0.95f, 0.95f);
      outStereo[outIdx + 1] = std::clamp(r, -0.95f, 0.95f);
    }

    offset += chunk;
  }
}

} // namespace neon85
