#include <platform/Posix/IntervalTimerImpl.h>
#include <platform/Posix/timespec_calc.h>
#include <bounds.h>

// throws std::bad_alloc, ConfigurationException
IntervalTimerImpl::IntervalTimerImpl(MessageLog& log, const uint16_t interval_msec):
    IntervalTimer::IntervalTimer(log, interval_msec)
{
    const int begin_time_rc = clock_gettime(CLOCK_MONOTONIC, &begin_timestamp);
    if (begin_time_rc == 0)
    {
        timer_operative = true;
    }

    set_interval_impl(interval_msec);

    timespec_calc::add_time_msec(begin_timestamp, timeout_timestamp, timer_interval_msec);
}

IntervalTimerImpl::~IntervalTimerImpl() noexcept
{
}

void IntervalTimerImpl::set_interval(const uint16_t interval_msec) noexcept
{
    const bool updated = interval_msec != timer_interval_msec;
    set_interval_impl(interval_msec);

    if (updated)
    {
        timespec_calc::add_time_msec(begin_timestamp, timeout_timestamp, timer_interval_msec);
    }
}

// @throws TimerException
void IntervalTimerImpl::update_timer()
{
    const int begin_time_rc = clock_gettime(CLOCK_MONOTONIC, &begin_timestamp);
    if (begin_time_rc == 0)
    {
        timespec_calc::add_time_msec(begin_timestamp, timeout_timestamp, timer_interval_msec);
    }
    else
    {
        timer_operative = false;
        throw TimerException();
    }
}

bool IntervalTimerImpl::is_timed_out()
{
    bool timed_out = true;
    struct timespec now_timestamp;
    int rc = clock_gettime(CLOCK_MONOTONIC, &now_timestamp);
    if (rc == 0)
    {
        timed_out = timespec_calc::is_later(timeout_timestamp, now_timestamp);
    }
    else
    {
        timer_operative = false;
    }
    return timed_out;
}

uint16_t IntervalTimerImpl::remaining_duration()
{
    uint16_t remain = 0;
    if (timer_armed)
    {
        struct timespec now_timestamp;
        int rc = clock_gettime(CLOCK_MONOTONIC, &now_timestamp);
        if (rc == 0)
        {
            if (!timespec_calc::is_later(timeout_timestamp, now_timestamp))
            {
                uint32_t duration = 0;
                timespec_calc::get_duration_msec(now_timestamp, timeout_timestamp, duration);

                remain = static_cast<uint16_t> (
                    bounds(static_cast<uint32_t> (0), duration, static_cast<uint32_t> (MAX_INTERVAL_MSEC))
                );
            }
        }
        else
        {
            timer_operative = false;
        }
    }
    return remain;
}
