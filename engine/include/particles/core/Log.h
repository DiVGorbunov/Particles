#pragma once

#include <format>
#include <string_view>
#include <utility>

namespace particles {

enum class LogLevel
{
    Info,
    Warning,
    Error,
};

namespace detail {
void WriteLog(LogLevel level, std::string_view message);
}

template <typename... Args>
void LogInfo(std::format_string<Args...> fmt, Args&&... args)
{
    detail::WriteLog(LogLevel::Info, std::format(fmt, std::forward<Args>(args)...));
}

template <typename... Args>
void LogWarning(std::format_string<Args...> fmt, Args&&... args)
{
    detail::WriteLog(LogLevel::Warning, std::format(fmt, std::forward<Args>(args)...));
}

template <typename... Args>
void LogError(std::format_string<Args...> fmt, Args&&... args)
{
    detail::WriteLog(LogLevel::Error, std::format(fmt, std::forward<Args>(args)...));
}

} // namespace particles
