#include "platform/audio_out.h"

#include <windows.h>
#include <mmsystem.h>
#include <dsound.h>
#include <mmreg.h>

#include <algorithm>
#include <cstring>
#include <vector>

#include "core/background.h"
#include "core/log_line.h"

namespace evermore {
namespace {

constexpr std::size_t kFrames = 512;
constexpr int kBuffers = 3;  // zusammen knapp 50 ms im Ring
constexpr DWORD kChunk = kFrames * 4;
constexpr DWORD kRing = kChunk * kBuffers;

struct ComInit {
    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    ~ComInit() {
        if (SUCCEEDED(hr)) CoUninitialize();
    }
    ComInit() = default;
    ComInit(const ComInit&) = delete;
    ComInit& operator=(const ComInit&) = delete;
};

// Ring aus kBuffers Blöcken in einem DirectSound-Puffer (läuft ab Windows XP); der Thread schreibt jeden Block, den der
// Abspielzeiger frei gegeben hat.
struct Ring {
    IDirectSound* ds = nullptr;
    IDirectSoundBuffer* buf = nullptr;
    DWORD write = 0;  // nächste Schreibstelle in Bytes
    Ring() = default;
    Ring(const Ring&) = delete;
    Ring& operator=(const Ring&) = delete;
    ~Ring() {
        if (buf) {
            buf->Stop();
            buf->Release();
        }
        if (ds) ds->Release();
    }

    bool open(int rate) {
        if (FAILED(DirectSoundCreate(nullptr, &ds, nullptr))) return false;
        // Der Desktop als Fenster genügt; GLOBALFOCUS lässt den Ton auch im Hintergrund weiterlaufen.
        if (FAILED(ds->SetCooperativeLevel(GetDesktopWindow(), DSSCL_PRIORITY))) return false;
        WAVEFORMATEX fmt = {};
        fmt.wFormatTag = WAVE_FORMAT_PCM;
        fmt.nChannels = 2;
        fmt.nSamplesPerSec = static_cast<DWORD>(rate);
        fmt.wBitsPerSample = 16;
        fmt.nBlockAlign = 4;
        fmt.nAvgBytesPerSec = fmt.nSamplesPerSec * 4;
        DSBUFFERDESC desc = {};
        desc.dwSize = sizeof(desc);
        desc.dwFlags = DSBCAPS_GETCURRENTPOSITION2 | DSBCAPS_GLOBALFOCUS;
        desc.dwBufferBytes = kRing;
        desc.lpwfxFormat = &fmt;
        return SUCCEEDED(ds->CreateSoundBuffer(&desc, &buf, nullptr));
    }

    // Schreibt einen Block an die Schreibstelle. false: Puffer verloren und nicht wiederherzustellen oder Fehler.
    bool put(const std::int16_t* lr) {
        void *p1 = nullptr, *p2 = nullptr;
        DWORD n1 = 0, n2 = 0;
        HRESULT hr = buf->Lock(write, kChunk, &p1, &n1, &p2, &n2, 0);
        if (hr == DSERR_BUFFERLOST) {
            buf->Restore();
            hr = buf->Lock(write, kChunk, &p1, &n1, &p2, &n2, 0);
        }
        if (FAILED(hr)) return false;
        std::memcpy(p1, lr, n1);
        if (p2) std::memcpy(p2, reinterpret_cast<const char*>(lr) + n1, n2);
        buf->Unlock(p1, n1, p2, n2);
        write = (write + kChunk) % kRing;
        return true;
    }

    // Bytes zwischen Schreibstelle und Abspielzeiger, die schon abgespielt sind und überschrieben werden dürfen.
    DWORD free_bytes() const {
        DWORD play = 0, ignore = 0;
        if (FAILED(buf->GetCurrentPosition(&play, &ignore))) return 0;
        return (play + kRing - write) % kRing;
    }
};

}  // namespace

AudioOut::AudioOut() = default;

AudioOut::~AudioOut() {
    stop();
}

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
    Ring ring;
    std::vector<std::int16_t> block(kFrames * 2);
    bool ok = ring.open(rate);
    // Erst alles füllen, dann abspielen: so beginnt der Ton mit Inhalt statt mit Stille.
    for (int i = 0; ok && i < kBuffers; ++i) {
        source(block.data(), kFrames);
        ok = ring.put(block.data());
    }
    if (!ok || FAILED(ring.buf->Play(0, 0, DSBPLAY_LOOPING))) {
        log_line("Ton: DirectSound nicht verfügbar, keine Ausgabe");
        running_ = false;
        return;
    }
    while (!quit_) {
        if (ring.free_bytes() < kChunk) {
            Sleep(4);
            continue;
        }
        source(block.data(), kFrames);
        if (!ring.put(block.data())) {
            log_line("Ton: DirectSound nimmt keine Daten mehr an, Ausgabe beendet");
            break;
        }
    }
    running_ = false;
}

}  // namespace evermore
