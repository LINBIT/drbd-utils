#include <platform/NT/IntervalTimerImpl.h>

#include <bounds.h>

// throws std::bad_alloc, ConfigurationException
IntervalTimerImpl::IntervalTimerImpl(MessageLog& log, const uint16_t interval_msec):
    IntervalTimer::IntervalTimer(log, interval_msec)
{
    begin_timestamp = static_cast<uint64_t> (GetTickCount64());
    set_interval_impl(interval_msec);

    timeout_timestamp = begin_timestamp + timer_interval_msec;
    timer_operative = true;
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
        timeout_timestamp = begin_timestamp + timer_interval_msec;
    }
}

// @throws TimerException
void IntervalTimerImpl::update_timer()
{
    begin_timestamp = GetTickCount64();
    timeout_timestamp = begin_timestamp + timer_interval_msec;
}

bool IntervalTimerImpl::is_timed_out()
{
    std::uint64_t now_timestamp = static_cast<std::uint64_t> (GetTickCount64());
    return now_timestamp >= timeout_timestamp;
}

uint16_t IntervalTimerImpl::remaining_duration()
{
    uint16_t remain = 0;
    if (timer_armed)
    {
        std::uint64_t now_timestamp = static_cast<std::uint64_t> (GetTickCount64());

        if (now_timestamp < timeout_timestamp)
        {
            std::uint64_t duration = timeout_timestamp - now_timestamp;
            remain = static_cast<std::uint16_t> (
                bounds(static_cast<std::uint64_t> (0), duration, static_cast<uint64_t> (MAX_INTERVAL_MSEC))
            );
        }
    }
    return remain;
}
