// oboe_audio.h — plays the game's sound through Oboe (AAudio or OpenSL ES).
//
// Oboe calls onAudioReady on its own high-priority thread whenever the device
// needs more sound. That callback only copies from the Emulator's lock-free
// ring buffer: no locks, no allocation, no logging.
#pragma once

#include "khel/emulator.h"

#include <oboe/Oboe.h>

#include <atomic>
#include <memory>
#include <mutex>

namespace khel::android {

class OboeAudio : public oboe::AudioStreamDataCallback, public oboe::AudioStreamErrorCallback {
public:
    explicit OboeAudio(Emulator& emulator) : emulator_(emulator) {}
    ~OboeAudio() override { stop(); }

    bool start();
    void stop();

    oboe::DataCallbackResult onAudioReady(oboe::AudioStream* stream, void* data, int32_t frames) override;
    // Called when the device changes (e.g. HDMI or Bluetooth audio reconnects).
    void onErrorAfterClose(oboe::AudioStream* stream, oboe::Result error) override;

private:
    bool open_locked();

    Emulator& emulator_;
    std::mutex mutex_;
    std::shared_ptr<oboe::AudioStream> stream_;
    std::atomic<bool> wanted_{false};
};

}  // namespace khel::android
