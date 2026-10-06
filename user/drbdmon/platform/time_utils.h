#ifndef TIME_UTILS_H
#define TIME_UTILS_H

#include <ctime>

// Platform-specific time functions
// Implemented in platform/Posix/posix_utils.cpp and platform/NT/winnt_utils.cpp
namespace time_utils
{
    // Thread-safe conversion of a time value to UTC calendar fields
    // Returns false if the conversion failed
    bool to_utc_fields(const std::time_t time_value, std::tm& fields) noexcept;
}

#endif /* TIME_UTILS_H */
