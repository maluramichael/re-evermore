#include "autopilot/record.h"

#include <windows.h>

#include <format>
#include <fstream>
#include <string>
#include <vector>

#include "game/game.h"
#include "game/game_audio.h"

namespace evermore::autopilot {
namespace {

// Feste Bildgröße für ffmpeg: das Doppelte der SNES-Fläche, so passen 256er und 512er Bilder ohne Verlust hinein.
constexpr int kWidth = 512;
constexpr int kHeight = 448;

enum class Input { None, Pipe };

// Ein ffmpeg-Prozess, auf Wunsch mit Eingabe über eine Pipe. Meldungen in log.
class Ffmpeg {
public:
    Ffmpeg() = default;
    Ffmpeg(const Ffmpeg&) = delete;
    Ffmpeg& operator=(const Ffmpeg&) = delete;
    Ffmpeg(Ffmpeg&&) = delete;
    Ffmpeg& operator=(Ffmpeg&&) = delete;
    ~Ffmpeg() { finish(); }

    bool start(const std::wstring& args, const std::filesystem::path& log, Input input) {
        SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
        HANDLE read = nullptr;
        if (input == Input::Pipe && !CreatePipe(&read, &input_, &inherit, 1 << 22)) return false;
        if (read) SetHandleInformation(input_, HANDLE_FLAG_INHERIT, 0);
        HANDLE messages = CreateFileW(log.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit,
                                      OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdInput = read;
        si.hStdOutput = messages;
        si.hStdError = messages;
        PROCESS_INFORMATION pi{};
        std::wstring command = L"ffmpeg -y -nostats -loglevel error " + args;
        const bool ok = CreateProcessW(nullptr, command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr,
                                       nullptr, &si, &pi) != 0;
        if (read) CloseHandle(read);
        if (messages != INVALID_HANDLE_VALUE) CloseHandle(messages);
        if (!ok) return false;
        CloseHandle(pi.hThread);
        process_ = pi.hProcess;
        return true;
    }

    bool write(const void* data, std::size_t bytes) {
        const char* from = static_cast<const char*>(data);
        while (bytes > 0) {
            DWORD done = 0;
            if (!WriteFile(input_, from, static_cast<DWORD>(bytes), &done, nullptr)) return false;
            from += done;
            bytes -= done;
        }
        return true;
    }

    // Eingabe schließen und auf das Ende warten; true: Exitcode 0.
    bool finish() {
        if (input_) CloseHandle(input_);
        input_ = nullptr;
        if (!process_) return false;
        DWORD code = 1;
        WaitForSingleObject(process_, INFINITE);
        GetExitCodeProcess(process_, &code);
        CloseHandle(process_);
        process_ = nullptr;
        return code == 0;
    }

private:
    HANDLE input_ = nullptr;
    HANDLE process_ = nullptr;
};

std::wstring quoted(const std::filesystem::path& path) {
    return L"\"" + path.wstring() + L"\"";
}

// 4:3 in 1080 Zeilen: ganzzahlig hoch, dann flächig auf 1440x1080 (scharfe Kanten ohne Flimmern). BT.709 wie HD.
std::wstring encode_args(int hz) {
    return std::format(
        L"-f rawvideo -pix_fmt bgra -s {}x{} -r {} -i - -vf "
        L"scale=iw*4:ih*4:flags=neighbor,scale=1440:1080:flags=area:out_color_matrix=bt709,format=yuv420p,"
        L"pad=1920:1080:240:0 -c:v libx264 -preset medium -crf 18 -colorspace bt709 -color_primaries bt709 "
        L"-color_trc bt709 ",
        kWidth, kHeight, hz);
}

void scale_into(const Image& img, std::vector<std::uint32_t>& canvas) {
    for (int y = 0; y < kHeight; ++y)
        for (int x = 0; x < kWidth; ++x)
            canvas[static_cast<std::size_t>(y) * kWidth + x] = img.at(x * img.width / kWidth, y * img.height / kHeight);
}

// Die Zieldatei und was neben ihr beim Aufnehmen liegt.
struct Files {
    explicit Files(const std::filesystem::path& file)
        : target(file),
          video(file.wstring() + L".video.mp4"),
          sound(file.wstring() + L".pcm"),
          log(file.wstring() + L".ffmpeg.log") {}
    std::filesystem::path target, video, sound, log;
};

// Bild und Ton zur Zieldatei zusammenlegen.
bool join(const Files& files, int rate) {
    Ffmpeg mux;
    const std::wstring args = L"-i " + quoted(files.video) + L" -f s16le -ar " + std::to_wstring(rate) + L" -ac 2 -i " +
                              quoted(files.sound) + L" -c:v copy -c:a aac -b:a 192k -movflags +faststart " +
                              quoted(files.target);
    return mux.start(args, files.log, Input::None) && mux.finish();
}

// Nach gelungener Aufnahme bleibt nur das Video, dazu die Meldungen von ffmpeg, falls es welche gab.
void clean_up(const Files& files) {
    std::error_code ec;
    std::filesystem::remove(files.video, ec);
    std::filesystem::remove(files.sound, ec);
    // Kein file_size: clang-tidy meldet in der Bibliothek dahinter einen Fehlalarm.
    if (std::ifstream(files.log).peek() == std::ifstream::traits_type::eof()) std::filesystem::remove(files.log, ec);
}

}  // namespace

Result record(const game::GameData& data, Options options, const std::filesystem::path& file) {
    const Files files(file);
    const int hz = options.logic_hz;
    const int rate = game::output_rate(hz);
    const auto failed = [](const std::string& why) {
        Result r;
        r.failure = why;
        return r;
    };
    std::error_code ec;
    std::filesystem::remove(files.log, ec);
    std::ofstream pcm(files.sound, std::ios::binary);
    if (!pcm) return failed("Aufnahme: Tondatei lässt sich nicht anlegen");
    Ffmpeg encoder;
    if (!encoder.start(encode_args(hz) + quoted(files.video), files.log, Input::Pipe))
        return failed("Aufnahme: ffmpeg startet nicht");

    std::vector<std::uint32_t> canvas(static_cast<std::size_t>(kWidth) * kHeight);
    bool written = true;
    bool heard = false;  // im laufenden Logikbild kam Ton
    options.audio = [&](std::span<const std::int16_t> lr) {
        heard = !lr.empty();
        pcm.write(reinterpret_cast<const char*>(lr.data()), static_cast<std::streamsize>(lr.size_bytes()));
    };
    options.shown = [&](const game::Game& game, int) {
        const Image img = game.picture();
        scale_into(img, canvas);
        // Pause und Laden machen keinen Tonschritt: dort ein Bild Stille, sonst läge der Ton danach zu früh.
        if (!heard) {
            const std::vector<std::int16_t> quiet(static_cast<std::size_t>(rate / hz) * 2);
            pcm.write(reinterpret_cast<const char*>(quiet.data()),
                      static_cast<std::streamsize>(quiet.size() * sizeof(std::int16_t)));
        }
        heard = false;
        written = encoder.write(canvas.data(), canvas.size() * sizeof(canvas[0]));
        return written;
    };
    Result result = play(data, options);
    pcm.close();
    const bool encoded = encoder.finish() && written;
    if (!encoded || !join(files, rate)) {
        result.failure = "Aufnahme: ffmpeg ist gescheitert, siehe " + files.log.filename().string();
        result.stopped = false;
        return result;
    }
    clean_up(files);
    return result;
}

}  // namespace evermore::autopilot
