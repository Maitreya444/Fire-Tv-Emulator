#include "oboe_audio.h"

#include "khel/log.h"

namespace khel::android {

bool OboeAudio::open_locked() {
    oboe::AudioStreamBuilder builder;
    builder.setDirection(oboe::Direction::Output)
        ->setPerformanceMode(oboe::PerformanceMode::LowLatency)
        ->setSharingMode(oboe::SharingMode::Exclusive)
        ->setFormat(oboe::AudioFormat::I16)
        ->setChannelCount(oboe::ChannelCount::Stereo)
        ->setUsage(oboe::Usage::Game)
        ->setDataCallback(this)
        ->setErrorCallback(this);
    const oboe::Result result = builder.openStream(stream_);
    if (result != oboe::Result::OK) {
        KHEL_LOGE("audio: could not open stream: %s", oboe::convertToText(result));
        stream_.reset();
        return false;
    }
    // Two bursts of buffering: low latency, with one burst of safety.
    const int32_t burst = stream_->getFramesPerBurst();
    stream_->setBufferSizeInFrames(burst * 2);
    emulator_.set_audio_output(stream_->getSampleRate(), static_cast<unsigned>(burst));
    KHEL_LOGI("audio: %d Hz, burst %d frames, %s", stream_->getSampleRate(), burst,
              stream_->getAudioApi() == oboe::AudioApi::AAudio ? "AAudio" : "OpenSL ES");
    if (stream_->requestStart() != oboe::Result::OK) {
        KHEL_LOGE("audio: could not start stream");
        stream_->close();
        stream_.reset();
        return false;
    }
    return true;
}

bool OboeAudio::start() {
    std::lock_guard<std::mutex> lock(mutex_);
    wanted_ = true;
    if (stream_) return true;
    return open_locked();
}

void OboeAudio::stop() {
    std::lock_guard<std::mutex> lock(mutex_);
    wanted_ = false;
    if (stream_) {
        stream_->stop();
        stream_->close();
        stream_.reset();
    }
}

oboe::DataCallbackResult OboeAudio::onAudioReady(oboe::AudioStream*, void* data, int32_t frames) {
    emulator_.read_audio(static_cast<std::int16_t*>(data), static_cast<std::size_t>(frames));
    return oboe::DataCallbackResult::Continue;
}

void OboeAudio::onErrorAfterClose(oboe::AudioStream*, oboe::Result error) {
    KHEL_LOGW("audio: stream closed (%s), reopening", oboe::convertToText(error));
    std::lock_guard<std::mutex> lock(mutex_);
    stream_.reset();
    if (wanted_) open_locked();
}

}  // namespace khel::android
