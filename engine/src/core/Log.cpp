#include "particles/core/Log.h"

#include <cstdio>

namespace particles::detail {

namespace {

const char* ToString(LogLevel level)
{
    switch (level)
    {
    case LogLevel::Info:    return "info";
    case LogLevel::Warning: return "warn";
    case LogLevel::Error:   return "error";
    }
    return "?";
}

} // namespace

void WriteLog(LogLevel level, std::string_view message)
{
    // On the web stdout maps to console.log and stderr to console.error.
    std::FILE* out = level == LogLevel::Info ? stdout : stderr;
    std::fprintf(out, "[particles][%s] %.*s\n", ToString(level), static_cast<int>(message.size()), message.data());
    std::fflush(out);
}

} // namespace particles::detail
