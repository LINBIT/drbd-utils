#ifndef EVENTSSOURCESPAWNER_H
#define EVENTSSOURCESPAWNER_H

#include <default_types.h>
#include <new>
#include <string>
#include <stdexcept>
#include <chrono>

#include <EventsSource.h>
#include <MessageLog.h>
#include <exceptions.h>

extern "C"
{
    #include <windows.h>
}

class EventsSourceSpawner : public EventsSource
{
  public:
    static const char* const EVENTS_PROGRAM_CMDLINE;
    static const char* const SAVED_EVENTS_PROGRAM_CMDLINE;

    static const DWORD OUT_BUFFER_SIZE;
    static const DWORD IN_BUFFER_SIZE;

    DWORD   this_proc_id        {0};

    HANDLE  events_source_proc  {INVALID_HANDLE_VALUE};

    HANDLE  events_pipe         {INVALID_HANDLE_VALUE};
    HANDLE  errors_pipe         {INVALID_HANDLE_VALUE};

    HANDLE  events_writer       {INVALID_HANDLE_VALUE};
    HANDLE  errors_writer       {INVALID_HANDLE_VALUE};

    std::string         events_pipe_name;
    std::string         errors_pipe_name;

    EventsSourceSpawner(MessageLog& log_ref);
    virtual ~EventsSourceSpawner() noexcept;

    // @throws std::bad_alloc, EventSourceException
    virtual void spawn_source(const std::string* const save_file_path_ptr) override;

    // @throws EventsSourceException
    virtual void cleanup_child_processes() override;

    virtual HANDLE get_events_pipe();
    virtual HANDLE get_errors_pipe();

  private:
    MessageLog&     log;

    HANDLE create_pipe(const std::string& pipe_name);
    HANDLE create_pipe_writer(const std::string& pipe_name);
};

#endif /* EVENTSSOURCESPAWNER_H */
