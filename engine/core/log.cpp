#include "core/log.h"

#include <cstdio>
#include <memory>
#include <mutex>

#include "core/file_open.h"

namespace evermore {
namespace {

struct FileCloser {
    void operator()(FILE* f) const { std::fclose(f); }
};

// Das eine Protokoll des Prozesses. Der Tonthread (audio/sound) schreibt neben dem Hauptthread, daher der Mutex; die
// Datei schließt der unique_ptr beim Beenden oder beim nächsten log_open.
struct LogSink {
    std::mutex mutex;
    std::unique_ptr<FILE, FileCloser> file;
    std::string step = "start";
};

LogSink& sink() {
    static LogSink s;
    return s;
}

}  // namespace

void log_open(const std::wstring& path) {
    LogSink& s = sink();
    const std::lock_guard<std::mutex> lock(s.mutex);
    s.file.reset(open_file(path, L"wb"));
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

void log_step(const char* name) {
    {
        LogSink& s = sink();
        const std::lock_guard<std::mutex> lock(s.mutex);
        s.step = name;
    }
    log_line(std::string("Step: ") + name);
}

void log_end(int exit_code) {
    std::string step;
    {
        LogSink& s = sink();
        const std::lock_guard<std::mutex> lock(s.mutex);
        step = s.step;
    }
    log_line("End: exit code " + std::to_string(exit_code) + " after step: " + step);
}

}  // namespace evermore
