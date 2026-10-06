#ifndef MACOS_EVENTSIO_H
#define	MACOS_EVENTSIO_H

#include <default_types.h>
#include <new>
#include <memory>
#include <stdexcept>
#include <platform/Posix/EventsSourceSpawner.h>
#include <CoreIo.h>
#include <EventsIoWakeup.h>
#include <terminal/KeyCodes.h>
#include <terminal/MouseEvent.h>
#include <exceptions.h>
#include <platform/Posix/InputSequenceDecoder.h>

extern "C"
{
    #include <unistd.h>
    #include <signal.h>
    #include <sys/types.h>
    #include <sys/event.h>
    #include <sys/time.h>
    #include <time.h>
}

class EventsIo : public CoreIo, public EventsIoWakeup
{
  public:
    static const size_t MAX_LINE_LENGTH {1024};
    static const size_t ERROR_BUFFER_SIZE {1024};
    static const size_t DISCARD_BUFFER_SIZE {1024};

    // @throws std::bad_alloc, EventsIoException
    explicit EventsIo(EventsSource& evt_source);
    virtual ~EventsIo() noexcept;

    EventsIo(const EventsIo& orig) = delete;
    EventsIo& operator=(const EventsIo& orig) = delete;
    EventsIo(EventsIo&& orig) = delete;
    EventsIo& operator=(EventsIo&& orig) = delete;

    // @throws std::bad_alloc, EventsIoException
    virtual event wait_event(IntervalTimer& iv_timer) override;

    virtual void wakeup_wait() noexcept override;

    // Returns the current event line
    // @throws std::bad_alloc, EventsIoException
    virtual std::string* get_event_line() override;

    // Can be called optionally to free the current event line
    // Otherwise, the current event line will be freed whenever the next
    // event line is prepared, or upon destruction of the EventsIo instance
    virtual void free_event_line() override;

    // @throws std::bad_alloc, EventsIoException
    virtual signal_type get_signal() override;

    virtual uint32_t get_key_pressed() override;
    virtual MouseEvent& get_mouse_action() override;

  private:
    // Signals that are reported as events
    static const int SIGNALS[];
    static const int SIGNALS_COUNT;
    // Number of file descriptors that are observed for incoming data
    static const int FD_SLOTS_COUNT;
    // Number of kevent datastructure slots
    static const int CTL_SLOTS_COUNT;

    uint32_t    key     {KeyCodes::NONE};

    int poll_fd         {-1};
    int events_fd       {-1};
    int error_fd        {-1};
    int stdin_fd        {STDIN_FILENO};
    int wakeup_fd[2]    {-1, -1};

    int  event_count    {0};
    int  current_event  {0};
    bool pending_events {false};

    // Number of the signal that is reported by the next get_signal() call
    int  fired_signal   {0};

    // Signals that were already pending when the signal events were registered
    sigset_t queued_signals;
    bool     have_queued_signals {false};

    const std::unique_ptr<InputSequenceDecoder> input_seq_dec;
    const std::unique_ptr<MouseEvent> mouse;

    const std::unique_ptr<struct kevent[]> fired_events;

    // Events processing
    const std::unique_ptr<char[]> events_buffer;
    const std::unique_ptr<char[]> error_buffer;
    const std::unique_ptr<char[]> discard_buffer;
    std::unique_ptr<std::string> event_line;

    size_t event_begin_pos {0};
    size_t events_length   {0};
    bool   events_eof      {false};
    bool   errors_eof      {false};
    bool   discard_line    {false};
    bool   line_pending    {false};
    bool   data_pending    {false};

    // @throws std::bad_alloc, EventsIoException
    void read_events();

    // @throws std::bad_alloc, EventsIoException
    void read_errors();

    // @throws std::bad_alloc, EventsIoException
    bool prepare_line();

    // @throws std::bad_alloc, EventsIoException
    void register_fd(const int fd);

    // @throws std::bad_alloc, EventsIoException
    void register_signal(const int sys_signal_id);

    // @throws std::bad_alloc, EventsIoException
    void set_fd_flags(const int fd, const bool nonblocking);

    bool dequeue_signal() noexcept;
    void clear_pending_signal(const int sys_signal_id) noexcept;

    // @throws EventsIoException
    void checked_int_rc(int rc) const;
    void cleanup() noexcept;
};

#endif	/* MACOS_EVENTSIO_H */
