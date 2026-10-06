#include <platform/Posix/timespec_calc.h>

namespace timespec_calc
{
    static constexpr std::int32_t F_KILO = 1000;
    static constexpr std::int32_t F_MEGA = 1000000;
    static constexpr std::int32_t F_GIGA = 1000000000;

    bool is_later(const struct timespec& timestamp_1st, const struct timespec& timestamp_2nd)
    {
        return (timestamp_2nd.tv_sec > timestamp_1st.tv_sec ||
            (timestamp_2nd.tv_sec == timestamp_1st.tv_sec && timestamp_2nd.tv_nsec > timestamp_1st.tv_nsec));
    }

    void add_time_msec(
        const struct timespec&  timestamp_in,
        struct timespec&        timestamp_out,
        const std::uint32_t     time_offset
    )
    {
        long nanosec = timestamp_in.tv_nsec + (time_offset % F_KILO) * F_MEGA;
        timestamp_out.tv_nsec = nanosec % F_GIGA;
        timestamp_out.tv_sec = timestamp_in.tv_sec + (time_offset / F_KILO) + (nanosec / F_GIGA);
    }

    bool get_duration_msec(
        const struct timespec&  timestamp_begin,
        const struct timespec&  timestamp_end,
        std::uint32_t&          duration
    )
    {
        bool valid = false;
        duration = 0;

        std::uint64_t diff = 0;
        if (timestamp_end.tv_nsec >= timestamp_begin.tv_nsec)
        {
            diff = (timestamp_end.tv_nsec - timestamp_begin.tv_nsec) / F_MEGA;
            diff += (timestamp_end.tv_sec - timestamp_begin.tv_sec) * F_KILO;
        }
        else
        {
            diff = ((F_GIGA - timestamp_begin.tv_nsec) + timestamp_end.tv_nsec) / F_MEGA;
            diff += ((timestamp_end.tv_sec - timestamp_begin.tv_sec) - 1) * F_KILO;
        }

        if (diff <= UINT32_MAX)
        {
            duration = static_cast<std::uint32_t> (diff);
            valid = true;
        }

        return valid;
    }
}
