#ifndef SYSTEMAPI_H
#define SYSTEMAPI_H

#include <default_types.h>
#include <memory>
#include <string>
#include <stdexcept>
#include <MessageLog.h>
#include <IntervalTimer.h>
#include <subprocess/SubProcess.h>
#include <terminal/TerminalControl.h>
#include <subprocess/SubProcessObserver.h>
#include <EventsSource.h>
#include <CoreIo.h>
#include <terminal/TermSize.h>
#include <terminal/DisplayIo.h>

class SystemApi
{
  public:
    virtual ~SystemApi() noexcept
    {
    }

    virtual void pre_thread_invocation()
    {
    }

    virtual void post_thread_invocation()
    {
    }

    // Called before the delay that precedes a reinitialization. Signals are otherwise kept blocked
    // across reinitializations, this allows exiting the program during the delay (e.g., by Ctrl-C).
    virtual void allow_exit_signals()
    {
    }

    virtual std::unique_ptr<EventsSource> create_events_source(MessageLog& msg_log) = 0;
    virtual std::unique_ptr<CoreIo> create_core_io(EventsSource& evt_source) = 0;
    virtual std::unique_ptr<SubProcess> create_subprocess_handler(SubProcessObserver* const observer_ref) = 0;
    virtual std::unique_ptr<TerminalControl> create_terminal_control() = 0;
    virtual std::unique_ptr<IntervalTimer> create_interval_timer(
        MessageLog&         msg_log,
        const std::uint16_t interval_msec
    ) = 0;
    virtual std::unique_ptr<TermSize> create_term_size_handler() = 0;
    virtual std::unique_ptr<DisplayIo> create_display_io() = 0;
    virtual std::string get_config_file_path() = 0;
    virtual void prepare_save_config_file() = 0;
    virtual std::string file_name_for_path(const std::string path) const = 0;
    virtual bool is_file_accessible(const char* const file_path) const = 0;
};

namespace system_api
{
    std::unique_ptr<SystemApi> create_system_api();
    bool init_security(MessageLog& log);
    void init_node_name(std::string& node_name);
    std::string get_build_platform();
    std::string get_kernel_info();
}

#endif /* SYSTEMAPI_H */
