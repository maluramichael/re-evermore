#include "platform/audio_out.h"

#include <windows.h>
#include <wrl/client.h>
#include <xaudio2.h>

#include <memory>
#include <vector>

#include "core/background.h"
#include "core/log.h"

namespace evermore {
namespace {

using Microsoft::WRL::ComPtr;

// Weckt den Ausgabethread, sobald XAudio2 einen Puffer fertig gespielt hat.
struct BufferEvents : IXAudio2VoiceCallback {
    HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    ~BufferEvents() {
        if (event) CloseHandle(event);
    }
    void STDMETHODCALLTYPE OnBufferEnd(void*) override { SetEvent(event); }
    void STDMETHODCALLTYPE OnStreamEnd() override {}
    void STDMETHODCALLTYPE OnVoiceProcessingPassEnd() override {}
    void STDMETHODCALLTYPE OnVoiceProcessingPassStart(UINT32) override {}
    void STDMETHODCALLTYPE OnBufferStart(void*) override {}
    void STDMETHODCALLTYPE OnLoopEnd(void*) override {}
    void STDMETHODCALLTYPE OnVoiceError(void*, HRESULT) override {}
};

// Stimmen gehören nicht der COM-Zählung, sie werden mit DestroyVoice freigegeben.
struct VoiceDeleter {
    void operator()(IXAudio2Voice* v) const {
        if (v) v->DestroyVoice();
    }
};

struct ComInit {
    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    ~ComInit() {
        if (SUCCEEDED(hr)) CoUninitialize();
    }
};

constexpr std::size_t kFrames = 512;
constexpr int kBuffers = 3;  // zusammen knapp 50 ms in der Warteschlange

WAVEFORMATEX pcm_format(int rate) {
    WAVEFORMATEX fmt = {};
    fmt.wFormatTag = WAVE_FORMAT_PCM;
    fmt.nChannels = 2;
    fmt.nSamplesPerSec = static_cast<DWORD>(rate);
    fmt.wBitsPerSample = 16;
    fmt.nBlockAlign = 4;
    fmt.nAvgBytesPerSec = fmt.nSamplesPerSec * 4;
    return fmt;
}

}  // namespace

bool AudioOut::start(const Source& source, int rate) {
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

void AudioOut::run(const Source& source, int rate) {
    const ComInit com;
    BufferEvents events;
    ComPtr<IXAudio2> xa;
    IXAudio2MasteringVoice* master_raw = nullptr;
    IXAudio2SourceVoice* voice_raw = nullptr;
    const WAVEFORMATEX fmt = pcm_format(rate);
    const bool ok = events.event && SUCCEEDED(XAudio2Create(&xa, 0, XAUDIO2_DEFAULT_PROCESSOR)) &&
                    SUCCEEDED(xa->CreateMasteringVoice(&master_raw)) &&
                    SUCCEEDED(xa->CreateSourceVoice(&voice_raw, &fmt, 0, 2.0f, &events));
    const std::unique_ptr<IXAudio2Voice, VoiceDeleter> master(master_raw);
    const std::unique_ptr<IXAudio2SourceVoice, VoiceDeleter> voice(voice_raw);
    if (!ok || FAILED(voice->Start())) {
        log_line("Ton: XAudio2 nicht verfügbar, keine Ausgabe");
        running_ = false;
        return;
    }
    std::vector<std::int16_t> buf[kBuffers];
    for (auto& b : buf) b.resize(kFrames * 2);
    int next = 0;
    while (!quit_) {
        XAUDIO2_VOICE_STATE st;
        voice->GetState(&st, XAUDIO2_VOICE_NOSAMPLESPLAYED);
        if (st.BuffersQueued >= kBuffers) {
            WaitForSingleObject(events.event, 50);
            continue;
        }
        source(buf[next].data(), kFrames);
        XAUDIO2_BUFFER xb = {};
        xb.AudioBytes = static_cast<UINT32>(kFrames * 4);
        xb.pAudioData = reinterpret_cast<const BYTE*>(buf[next].data());
        if (FAILED(voice->SubmitSourceBuffer(&xb))) {
            log_line("Ton: XAudio2 nimmt keine Puffer mehr an, Ausgabe beendet");
            break;
        }
        next = (next + 1) % kBuffers;
    }
    voice->Stop();
    running_ = false;
}

}  // namespace evermore
