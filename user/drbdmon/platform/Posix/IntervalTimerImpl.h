#ifndef INTERVALTIMERIMPL_H
#define	INTERVALTIMERIMPL_H

#include <IntervalTimer.h>
#include <default_types.h>
#include <exceptions.h>
#include <MessageLog.h>

extern "C"
{
    #include <time.h>
}

class IntervalTimerImpl : public IntervalTimer
{
  public:
    // throws std::bad_alloc, ConfigurationException
    IntervalTimerImpl(MessageLog& log, const uint16_t interval_msec);
    virtual ~IntervalTimerImpl() noexcept;
    IntervalTimerImpl(const IntervalTimer& orig) = delete;
    IntervalTimerImpl& operator=(const IntervalTimer& orig) = delete;
    IntervalTimerImpl(IntervalTimer&& orig) = delete;
    IntervalTimerImpl& operator=(IntervalTimer&& orig) = delete;

    virtual void set_interval(const uint16_t interval_msec) noexcept override;
    // @throws TimerException

    // @throws TimerException
    virtual void update_timer() override;
    // Returns true if the timeout is exceeded, otherwise false
    virtual bool is_timed_out() override;
    // Returns the remaining duration of the current interval in milliseconds if the timer is armed, otherwise 0
    virtual uint16_t remaining_duration() override;

  private:
    struct timespec begin_timestamp     {0};
    struct timespec timeout_timestamp   {0};
};

#endif	/* INTERVALTIMERIMPL_H */
