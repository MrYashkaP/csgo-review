#pragma once
#include <cstddef>
#include <cstdio>
#include <mutex>

namespace skeet::lab {
// Append-only CSV written to <dll folder>\logs\<stem>-<local time>.csv. The file
// opens on the first row. Any failure disables that log for the session and
// never reaches the caller.
class CsvLog {
public:
    CsvLog(const char* stem, const char* header, unsigned flush_every) noexcept;
    CsvLog(const CsvLog&) = delete;
    CsvLog& operator=(const CsvLog&) = delete;
#if defined(__GNUC__) || defined(__clang__)
    __attribute__((format(printf, 2, 3)))
#endif
    void row(const char* format, ...) noexcept;
    void flush() noexcept;

private:
    bool open_locked() noexcept;
    const char* stem_;
    const char* header_;
    unsigned flush_every_;
    unsigned pending_ = 0;
    std::FILE* file_ = nullptr;
    bool failed_ = false;
    std::mutex mutex_;
};
CsvLog& shot_csv() noexcept;
CsvLog& tick_csv() noexcept;
// Copies text into out with CSV-breaking characters replaced by spaces.
void csv_cell(char* out, std::size_t capacity, const char* text) noexcept;
} // namespace skeet::lab
