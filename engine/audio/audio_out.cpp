#include "audio/audio_out.h"

#include <windows.h>
#include <xaudio2.h>

#include <vector>

#include "core/background.h"
#include "core/log.h"

namespace evermore::audio {
namespace {

// Weckt den Ausgabethread, sobald XAudio2 einen Puffer fertig gespielt hat.
struct BufferEvents : IXAudio2VoiceCallback {
    HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    ~BufferEvents() { CloseHandle(event); }
    void STDMETHODCALLTYPE OnBufferEnd(void*) override { SetEvent(event); }
    void STDMETHODCALLTYPE OnStreamEnd() override {}
    void STDMETHODCALLTYPE OnVoiceProcessingPassEnd() override {}
    void STDMETHODCALLTYPE OnVoiceProcessingPassStart(UINT32) override {}
    void STDMETHODCALLTYPE OnBufferStart(void*) override {}
    void STDMETHODCALLTYPE OnLoopEnd(void*) override {}
    void STDMETHODCALLTYPE OnVoiceError(void*, HRESULT) override {}
};

constexpr std::size_t kFrames = 1024;
constexpr int kBuffers = 3;

}  // namespace

bool AudioOut::start(Source source, int rate) {
    stop();
    if (background_mode()) return false;  // Hintergrundmodus: kein Ton
    quit_ = false;
    running_ = true;
    thread_ = std::thread([this, source, rate] { run(source, rate); });
    return true;
}

void AudioOut::stop() {
    quit_ = true;
    if (thread_.joinable()) thread_.join();
    running_ = false;
}

void AudioOut::run(Source source, int rate) {
    const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IXAudio2* xa = nullptr;
    IXAudio2MasteringVoice* master = nullptr;
    IXAudio2SourceVoice* voice = nullptr;
    BufferEvents events;
    std::vector<std::int16_t> buf[kBuffers];
    for (auto& b : buf) b.resize(kFrames * 2);
    WAVEFORMATEX fmt = {};
    fmt.wFormatTag = WAVE_FORMAT_PCM;
    fmt.nChannels = 2;
    fmt.nSamplesPerSec = static_cast<DWORD>(rate);
    fmt.wBitsPerSample = 16;
    fmt.nBlockAlign = 4;
    fmt.nAvgBytesPerSec = fmt.nSamplesPerSec * 4;
    if (FAILED(XAudio2Create(&xa, 0, XAUDIO2_DEFAULT_PROCESSOR)) || FAILED(xa->CreateMasteringVoice(&master)) ||
        FAILED(xa->CreateSourceVoice(&voice, &fmt, 0, 2.0f, &events))) {
        log_line("Ton: XAudio2 nicht verfügbar, keine Ausgabe");
    } else {
        int next = 0;
        voice->Start();
        while (!quit_) {
            XAUDIO2_VOICE_STATE st;
            voice->GetState(&st, XAUDIO2_VOICE_NOSAMPLESPLAYED);
            if (st.BuffersQueued < kBuffers) {
                source(buf[next].data(), kFrames);
                XAUDIO2_BUFFER xb = {};
                xb.AudioBytes = static_cast<UINT32>(kFrames * 4);
                xb.pAudioData = reinterpret_cast<const BYTE*>(buf[next].data());
                voice->SubmitSourceBuffer(&xb);
                next = (next + 1) % kBuffers;
                continue;
            }
            WaitForSingleObject(events.event, 50);
        }
        voice->Stop();
        voice->DestroyVoice();
    }
    if (master) master->DestroyVoice();
    if (xa) xa->Release();
    if (SUCCEEDED(co)) CoUninitialize();
    running_ = false;
}

}  // namespace evermore::audio
