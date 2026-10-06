#ifndef TIMESPEC_CALC_H
#define TIMESPEC_CALC_H

#include <cstdint>

extern "C"
{
    #include <time.h>
}

namespace timespec_calc
{
    // @return  true if timestamp_2nd encodes a point in time later than then timestamp_1st
    bool is_later(const struct timespec& timestamp_1st, const struct timespec& timestamp_2nd);

    // Adds time_offset milliseconds to timestamp_in and stores the result in timestamp_out
    void add_time_msec(
        const struct timespec&  timestamp_in,
        struct timespec&        timestamp_out,
        const std::uint32_t     time_offset
    );

    // Calculates the duration between timestamp_begin and timestamp_end in milliseconds.
    // timestamp_end must be a point in time later than or identical to timestamp_begin
    // @return True if the result is within std::uint32_t range and was stored, otherwise false
    bool get_duration_msec(
        const struct timespec&  timestamp_begin,
        const struct timespec&  timestamp_end,
        std::uint32_t&          duration
    );
}

#endif // TIMESPEC_CALC_H
