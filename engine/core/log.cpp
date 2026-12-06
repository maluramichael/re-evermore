#include "core/log.h"

#include <cstdio>
#include <memory>
#include <mutex>

namespace evermore {
namespace {

struct FileCloser {
    void operator()(FILE* f) const { std::fclose(f); }
};

// Das eine Protokoll des Prozesses. Der Tonthread (audio/music) schreibt neben dem Hauptthread, daher der Mutex; die
// Datei schließt der unique_ptr beim Beenden oder beim nächsten log_open.
struct LogSink {
    std::mutex mutex;
    std::unique_ptr<FILE, FileCloser> file;
};

LogSink& sink() {
    static LogSink s;
    return s;
}

}  // namespace

void log_open(const std::wstring& path) {
    LogSink& s = sink();
    const std::lock_guard<std::mutex> lock(s.mutex);
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"wb") != 0) f = nullptr;
    s.file.reset(f);
}

void log_line(const std::string& text) {
    LogSink& s = sink();
    const std::lock_guard<std::mutex> lock(s.mutex);
    std::fprintf(stderr, "%s\n", text.c_str());
    if (s.file) {
        std::fprintf(s.file.get(), "%s\r\n", text.c_str());
        std::fflush(s.file.get());
    }
}

}  // namespace evermore
