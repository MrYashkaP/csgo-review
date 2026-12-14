#include "skeet/lab_log.hpp"
#include <cstdarg>
#include <cwchar>
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace skeet::lab {
namespace {
bool log_directory(wchar_t* path, DWORD capacity) noexcept {
    HMODULE module = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(&log_directory), &module))
        return false;
    const DWORD length = GetModuleFileNameW(module, path, capacity);
    if (!length || length >= capacity)
        return false;
    wchar_t* slash = std::wcsrchr(path, L'\\');
    if (!slash)
        return false;
    slash[1] = L'\0';
    if (std::wcslen(path) + 5 >= capacity)
        return false;
    std::wcscat(path, L"logs");
    return CreateDirectoryW(path, nullptr) || GetLastError() == ERROR_ALREADY_EXISTS;
}
}

CsvLog::CsvLog(const char* stem, const char* header, unsigned flush_every) noexcept
    : stem_(stem), header_(header), flush_every_(flush_every ? flush_every : 1) {}

bool CsvLog::open_locked() noexcept {
    if (file_)
        return true;
    if (failed_)
        return false;
    failed_ = true;
    constexpr DWORD capacity = MAX_PATH + 64;
    wchar_t path[capacity]{};
    if (!log_directory(path, MAX_PATH))
        return false;
    SYSTEMTIME time{};
    GetLocalTime(&time);
    char suffix[64];
    std::snprintf(suffix, sizeof suffix, "\\%s-%04u%02u%02u-%02u%02u%02u.csv", stem_,
                  unsigned(time.wYear), unsigned(time.wMonth), unsigned(time.wDay),
                  unsigned(time.wHour), unsigned(time.wMinute), unsigned(time.wSecond));
    std::size_t length = std::wcslen(path);
    for (const char* c = suffix; *c && length + 1 < capacity; ++c)
        path[length++] = wchar_t(static_cast<unsigned char>(*c));
    path[length] = L'\0';
    file_ = _wfopen(path, L"w");
    if (!file_)
        return false;
    std::fputs(header_, file_);
    std::fputc('\n', file_);
    std::fflush(file_);
    failed_ = false;
    return true;
}

void CsvLog::row(const char* format, ...) noexcept {
    char buffer[1024];
    va_list arguments;
    va_start(arguments, format);
    const int written = std::vsnprintf(buffer, sizeof buffer, format, arguments);
    va_end(arguments);
    if (written < 0)
        return;
    std::lock_guard lock(mutex_);
    if (!open_locked())
        return;
    std::fputs(buffer, file_);
    std::fputc('\n', file_);
    if (++pending_ >= flush_every_) {
        std::fflush(file_);
        pending_ = 0;
    }
}

void CsvLog::flush() noexcept {
    std::lock_guard lock(mutex_);
    if (file_)
        std::fflush(file_);
    pending_ = 0;
}

// Never destroyed: the DLL's own teardown order is not ours to rely on. Shot
// rows flush immediately; tick rows flush every 64 lines.
CsvLog& shot_csv() noexcept {
    static CsvLog* log = new CsvLog(
        "shots",
        "time,event,shot_id,command,target,weapon,aimed_hitgroup,hit_chance,target_health,"
        "record_tick,shot_tick,resolver_index,resolver_mode,candidate,candidates,consensus_poses,"
        "outcome,reason,damage,hit_hitgroup,hit_target,evidence",
        1);
    return *log;
}
CsvLog& tick_csv() noexcept {
    static CsvLog* log = new CsvLog(
        "ticks",
        "command,last_outgoing,ack,choked,tick_base,mode,flags,available,limit,budget,"
        "shifting,previous_shift,send_packet,time,origin_x,origin_y,origin_z,velocity_x,velocity_y",
        64);
    return *log;
}

void csv_cell(char* out, std::size_t capacity, const char* text) noexcept {
    if (!capacity)
        return;
    std::size_t i = 0;
    for (; text && text[i] && i + 1 < capacity; ++i) {
        const char c = text[i];
        out[i] = (c == ',' || c == '"' || c == '\n' || c == '\r') ? ' ' : c;
    }
    out[i] = '\0';
}
} // namespace skeet::lab
