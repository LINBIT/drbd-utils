#ifndef INTERVALTIMER_H
#define	INTERVALTIMER_H

#include <default_types.h>
#include <exceptions.h>
#include <MessageLog.h>

class IntervalTimer
{
  public:
    // throws std::bad_alloc, ConfigurationException
    IntervalTimer(MessageLog& log, const uint16_t interval_msec);
    virtual ~IntervalTimer() noexcept;
    IntervalTimer(const IntervalTimer& orig) = delete;
    IntervalTimer& operator=(const IntervalTimer& orig) = delete;
    IntervalTimer(IntervalTimer&& orig) = delete;
    IntervalTimer& operator=(IntervalTimer&& orig) = delete;

    virtual void set_interval(const uint16_t interval_msec) noexcept;
    virtual uint16_t get_interval() noexcept final;

    // @throws TimerException
    virtual void update_timer() = 0;
    // Returns true if the timeout is exceeded or if the timer is not armed, otherwise false
    virtual bool is_timed_out() = 0;
    // Returns the remaining duration of the current interval in milliseconds
    virtual uint16_t remaining_duration() = 0;

    virtual bool is_armed() noexcept;
    // @throws TimerException
    virtual void arm_timer();
    virtual void cancel_arm_timer() noexcept;

    static const uint16_t   MAX_INTERVAL_MSEC;

  protected:
    uint16_t timer_interval_msec {0};
    bool timer_operative {false};
    bool timer_armed {false};

    virtual void set_interval_impl(const uint16_t interval_msec) noexcept;
};

#endif	/* INTERVALTIMER_H */
