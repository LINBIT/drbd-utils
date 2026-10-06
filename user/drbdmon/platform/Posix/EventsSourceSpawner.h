#ifndef EVENTSSOURCESPAWNER_H
#define	EVENTSSOURCESPAWNER_H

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
    #include <sys/types.h>
}

class EventsSourceSpawner : public EventsSource
{
  public:
    static const char* const EVENTS_PROGRAM;
    static const char* const EVENTS_PROGRAM_ARGS[];
    static const char* const SAVED_EVENTS_PROGRAM;

    static const unsigned int               WAITPID_REPEAT;
    static const std::chrono::milliseconds  WAITPID_WAIT;

    EventsSourceSpawner(MessageLog& logRef);
    virtual ~EventsSourceSpawner();

    EventsSourceSpawner(const EventsSourceSpawner& orig) = delete;
    EventsSourceSpawner& operator=(const EventsSourceSpawner& orig) = delete;
    EventsSourceSpawner(EventsSourceSpawner&& orig) = delete;
    EventsSourceSpawner& operator=(EventsSourceSpawner&& orig) = delete;

    virtual pid_t get_process_id();
    virtual int get_events_out_fd();
    virtual int get_events_err_fd();

    // @throws std::bad_alloc, EventSourceException
    virtual void spawn_source(const std::string* const save_file_path_ptr) override;

    // @throws EventsSourceException
    virtual void cleanup_child_processes() override;
  private:
    MessageLog& log;

    // @throws EventsSourceException
    void prepare_pipe_fd(int& fd);

    // @throws EventsSourceException
    void set_nonblocking(int fd);

    void set_stdin_nonblocking() noexcept;
    void restore_stdin_nonblocking() noexcept;

    // @throws EventsSourceException
    void checked_int_rc(int rc) const;

    // @throws EventsSourceException
    void cleanup_child_processes_impl();

    void terminate_child_process() noexcept;

    pid_t spawned_pid {-1};
    int   out_pipe_fd[2]  {-1, -1};
    int   err_pipe_fd[2]  {-1, -1};

    bool  stdin_flags_saved {false};
    int   stdin_orig_flags  {0};
};

#endif	/* EVENTSSOURCESPAWNER_H */
