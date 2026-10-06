#include <IntervalTimer.h>
#include <bounds.h>

const uint16_t IntervalTimer::MAX_INTERVAL_MSEC     = 10000;

// throws std::bad_alloc, ConfigurationException
IntervalTimer::IntervalTimer(MessageLog& log, const uint16_t interval_msec)
{
    set_interval_impl(interval_msec);
}

IntervalTimer::~IntervalTimer() noexcept
{
}

void IntervalTimer::set_interval(const uint16_t interval_msec) noexcept
{
    set_interval_impl(interval_msec);
}

void IntervalTimer::set_interval_impl(const uint16_t interval_msec) noexcept
{
    timer_interval_msec = bounds(static_cast<uint16_t> (0), interval_msec, MAX_INTERVAL_MSEC);
}

uint16_t IntervalTimer::get_interval() noexcept
{
    return timer_interval_msec;
}

bool IntervalTimer::is_armed() noexcept
{
    return timer_operative && timer_armed;
}

void IntervalTimer::arm_timer()
{
    timer_armed = true;
}

void IntervalTimer::cancel_arm_timer() noexcept
{
    timer_armed = false;
}
