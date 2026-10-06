#include <platform/MacOS/EventsIo.h>
#include <platform/Posix/timespec_calc.h>
#include <IntervalTimer.h>
#include <platform/Posix/posix_utils.h>
#include <cstring>

extern "C"
{
    #include <unistd.h>
    #include <fcntl.h>
    #include <errno.h>
}

// Signals that are reported as events
const int EventsIo::SIGNALS[] =
{
    SIGTERM,
    SIGHUP,
    SIGINT,
    SIGUSR1,
    SIGALRM,
    SIGWINCH,
    SIGCHLD
};
const int EventsIo::SIGNALS_COUNT   = static_cast<int> (sizeof (EventsIo::SIGNALS) / sizeof (EventsIo::SIGNALS[0]));
// Events source stdout, events source stderr, stdin, wakeup pipe
const int EventsIo::FD_SLOTS_COUNT  = 4;
// Number of kevent datastructure slots
const int EventsIo::CTL_SLOTS_COUNT = EventsIo::FD_SLOTS_COUNT + EventsIo::SIGNALS_COUNT;

// @throws std::bad_alloc, EventsIoException
EventsIo::EventsIo(EventsSource& evt_source):
    input_seq_dec(new InputSequenceDecoder()),
    mouse(new MouseEvent()),
    fired_events(new struct kevent[CTL_SLOTS_COUNT]),
    events_buffer(new char[MAX_LINE_LENGTH]),
    error_buffer(new char[ERROR_BUFFER_SIZE]),
    discard_buffer(new char[DISCARD_BUFFER_SIZE])
{
    sigemptyset(&queued_signals);
    try
    {
        EventsSourceSpawner* const spawner = dynamic_cast<EventsSourceSpawner*> (&evt_source);
        events_fd = spawner->get_events_out_fd();
        error_fd = spawner->get_events_err_fd();

        // Initialize the kqueue file descriptor
        poll_fd = kqueue();
        if (poll_fd == -1)
        {
            std::string error_msg("I/O channel selector initialization failed");
            std::string debug_info("kqueue() failed, errno=");
            debug_info += std::to_string(errno);
            throw EventsIoException(&error_msg, &debug_info, nullptr);
        }
        set_fd_flags(poll_fd, false);

        // Block the default signal handlers for the signals that are reported as events.
        // There is no signalfd on macOS, instead, kqueue reports the generation of a signal,
        // no matter whether the signal is blocked or not.
        // The signals stay blocked after this instance is destroyed, so that signals
        // received during reinitialization are reported by the next instance.
        sigset_t mask;
        checked_int_rc(sigemptyset(&mask));
        for (int idx = 0; idx < SIGNALS_COUNT; ++idx)
        {
            checked_int_rc(sigaddset(&mask, SIGNALS[idx]));
        }
        checked_int_rc(pthread_sigmask(SIG_BLOCK, &mask, nullptr));

        // macOS does not support pipe2()
        if (pipe(wakeup_fd) != 0)
        {
            std::string error_msg("Unable to setup an internal communication pipe");
            std::string debug_info("pipe(...) failed, errno=");
            debug_info += std::to_string(errno);
            throw EventsIoException(&error_msg, &debug_info, nullptr);
        }

        // Make the wakeup pipe nonblocking
        set_fd_flags(wakeup_fd[posix::PIPE_READ_SIDE], true);
        set_fd_flags(wakeup_fd[posix::PIPE_WRITE_SIDE], true);

        // Initialize kqueue event data structures
        static_cast<void> (std::memset(static_cast<void*> (fired_events.get()), 0,
                                       sizeof (struct kevent) * CTL_SLOTS_COUNT));

        // Register the kqueue events
        register_fd(events_fd);
        register_fd(error_fd);
        register_fd(stdin_fd);
        register_fd(wakeup_fd[posix::PIPE_READ_SIDE]);
        for (int idx = 0; idx < SIGNALS_COUNT; ++idx)
        {
            register_signal(SIGNALS[idx]);
        }

        // kqueue does not report signals that had been generated before the signal events were registered.
        // Signals received during reinitialization are still pending, because they are blocked, and are
        // reported by wait_event() before waiting for new events, like a signalfd would report them on Linux.
        sigset_t pending_mask;
        checked_int_rc(sigemptyset(&pending_mask));
        checked_int_rc(sigpending(&pending_mask));
        for (int idx = 0; idx < SIGNALS_COUNT; ++idx)
        {
            if (sigismember(&pending_mask, SIGNALS[idx]) == 1)
            {
                checked_int_rc(sigaddset(&queued_signals, SIGNALS[idx]));
                have_queued_signals = true;
            }
        }
    }
    catch (EventsIoException&)
    {
        // Cleanup modifies errno, so the relevant information must be cached
        bool os_call_oom = (errno == ENOMEM);
        cleanup();

        if (os_call_oom)
        {
            throw std::bad_alloc();
        }
        throw;
    }
    catch (std::bad_alloc&)
    {
        cleanup();

        throw;
    }
}

EventsIo::~EventsIo() noexcept
{
    cleanup();
}

void EventsIo::wakeup_wait() noexcept
{
    // Full pipe, etc. are ignored, because the only purpose of the pipe is to wake up the kqueue wait,
    // which is going to happen anyway if there is something in the pipe already
    errno = 0;
    int rc = 0;
    do
    {
        char wakeup_byte = 0;
        errno = 0;
        rc = write(wakeup_fd[posix::PIPE_WRITE_SIDE], static_cast<void*> (&wakeup_byte), 1);
    }
    while (rc != 0 && errno == EINTR);
}

// @throws std::bad_alloc, EventsIoException
void EventsIo::register_fd(const int fd)
{
    struct kevent event_ctl;
    EV_SET(&event_ctl, fd, EVFILT_READ, EV_ADD, 0, 0, nullptr);
    int rc = kevent(poll_fd, &event_ctl, 1, nullptr, 0, nullptr);
    if (rc != 0)
    {
        std::string error_msg("I/O channel registration failed");
        std::string debug_info("kevent(..., EVFILT_READ, ...) failed, errno=");
        debug_info += std::to_string(errno);
        throw EventsIoException(&error_msg, &debug_info, nullptr);
    }
}

// @throws std::bad_alloc, EventsIoException
void EventsIo::register_signal(const int sys_signal_id)
{
    struct kevent event_ctl;
    EV_SET(&event_ctl, sys_signal_id, EVFILT_SIGNAL, EV_ADD, 0, 0, nullptr);
    int rc = kevent(poll_fd, &event_ctl, 1, nullptr, 0, nullptr);
    if (rc != 0)
    {
        std::string error_msg("Signal handler initialization failed");
        std::string debug_info("kevent(..., EVFILT_SIGNAL, ...) failed, errno=");
        debug_info += std::to_string(errno);
        throw EventsIoException(&error_msg, &debug_info, nullptr);
    }
}

// Sets FD_CLOEXEC, and optionally O_NONBLOCK, on the specified file descriptor
// @throws std::bad_alloc, EventsIoException
void EventsIo::set_fd_flags(const int fd, const bool nonblocking)
{
    bool success = false;
    const int fd_flags = fcntl(fd, F_GETFD);
    if (fd_flags != -1 && fcntl(fd, F_SETFD, fd_flags | FD_CLOEXEC) != -1)
    {
        if (nonblocking)
        {
            const int io_flags = fcntl(fd, F_GETFL, 0);
            success = io_flags != -1 && fcntl(fd, F_SETFL, io_flags | O_NONBLOCK) != -1;
        }
        else
        {
            success = true;
        }
    }
    if (!success)
    {
        std::string error_msg("I/O channel configuration failed");
        std::string debug_info("fcntl(...) failed, errno=");
        debug_info += std::to_string(errno);
        throw EventsIoException(&error_msg, &debug_info, nullptr);
    }
}

// @throws std::bad_alloc, EventsIoException
EventsIo::event EventsIo::wait_event(IntervalTimer& iv_timer)
{
    EventsIo::event event_id = EventsIo::event::NONE;

    // If data is available in the buffer, look for event lines
    // This check is turned off by prepare_line() if all the available
    // data has been searched and more data must be read to find another
    // event lines
    // read_events() turns this check back on if more data was read
    if (data_pending)
    {
        if (prepare_line())
        {
            event_id = EventsIo::event::EVENT_LINE;
        }
    }

    // Report signals that were already pending when the signal events were registered
    if (event_id == EventsIo::event::NONE && have_queued_signals)
    {
        if (dequeue_signal())
        {
            event_id = EventsIo::event::SIGNAL;
        }
    }

    while (event_id == EventsIo::event::NONE)
    {
        if (!pending_events)
        {
            current_event = 0;

            bool use_timeout = iv_timer.is_armed();
            uint16_t remaining_msec = use_timeout ? iv_timer.remaining_duration() : 0;

            do
            {
                struct timespec wait_timeout;
                struct timespec* wait_timeout_ptr = nullptr;
                if (use_timeout)
                {
                    const struct timespec zero_time {0, 0};
                    timespec_calc::add_time_msec(zero_time, wait_timeout, remaining_msec);
                    wait_timeout_ptr = &wait_timeout;
                }

                errno = 0;
                event_count = kevent(poll_fd, nullptr, 0, fired_events.get(), CTL_SLOTS_COUNT, wait_timeout_ptr);
                if (event_count == 0)
                {
                    event_id = CoreIo::event::TIMEOUT;
                    pending_events = true;
                }
                else
                if (event_count > 0)
                {
                    pending_events = true;
                }
                else
                if (errno == 0 || errno == EINTR)
                {
                    if (use_timeout)
                    {
                        remaining_msec = iv_timer.remaining_duration();
                        if (remaining_msec == 0)
                        {
                            event_id = CoreIo::event::TIMEOUT;
                            pending_events = true;
                        }
                    }
                }
                else
                {
                    std::string error_msg("I/O channel selection failed");
                    std::string debug_info("kevent(...) failed, errno=");
                    debug_info += std::to_string(errno);
                    throw EventsIoException(&error_msg, &debug_info, nullptr);
                }
            }
            while (!pending_events);
        }

        if (event_count > 0)
        {
            const struct kevent& fired_event = fired_events[current_event];
            // The identifier is a file descriptor for EVFILT_READ events and
            // a signal number for EVFILT_SIGNAL events
            const int fired_id = static_cast<int> (fired_event.ident);
            const bool fd_ready = fired_event.filter == EVFILT_READ;
            if (fd_ready && fired_id == events_fd)
            {
                // Events source data available
                if (events_eof)
                {
                    std::string error_msg("The events stream was closed");
                    throw EventsIoException(&error_msg, nullptr, nullptr);
                }

                read_events();
                if (prepare_line())
                {
                    event_id = EventsIo::event::EVENT_LINE;
                }
            }
            else
            if (fd_ready && fired_id == error_fd)
            {
                if (errors_eof)
                {
                    std::string error_msg("The events source error stream was closed");
                    throw EventsIoException(&error_msg, nullptr, nullptr);
                }

                read_errors();
                std::string error_msg("The events source wrote to the stderr channel");
                throw EventsIoException(&error_msg, nullptr, nullptr);
            }
            else
            if (fd_ready && fired_id == stdin_fd)
            {
                // Data available on stdin
                {
                    // Consume input from stdin
                    char in_key = 0;
                    int read_count = 0;
                    do
                    {
                        errno = 0;
                        read_count = read(stdin_fd, &in_key, 1);
                    }
                    while (read_count == -1 && errno == EINTR);

                    if (read_count == 1)
                    {
                        key = input_seq_dec->input_char(in_key, *mouse);
                        if (key != KeyCodes::NONE)
                        {
                            event_id = EventsIo::event::STDIN;
                        }
                    }
                }
            }
            else
            if (fd_ready && fired_id == wakeup_fd[posix::PIPE_READ_SIDE])
            {
                // Events thread wakeup
                // Discard data in the wakeup pipe
                char* const discard_buffer_ptr = discard_buffer.get();
                ssize_t read_count = 0;
                do
                {
                    errno = 0;
                    read_count = read(wakeup_fd[posix::PIPE_READ_SIDE], discard_buffer_ptr, DISCARD_BUFFER_SIZE);
                }
                while ((read_count == -1 && errno == EINTR) || read_count >= 1);
                if (read_count == 0)
                {
                    std::string error_msg("The internal wakeup pipe stream was closed");
                    throw EventsIoException(&error_msg, nullptr, nullptr);
                }
                else
                if (errno != EAGAIN)
                {
                    std::string error_msg("Reading from the internal wakeup pipe stream failed");
                    std::string debug_info("read(wakeup_fd[posix::PIPE_READ_SIDE], ...) failed, errno=");
                    debug_info += std::to_string(errno);
                    throw EventsIoException(&error_msg, &debug_info, nullptr);
                }
                event_id = EventsIo::event::WAKEUP;
            }
            else
            if (fired_event.filter == EVFILT_SIGNAL)
            {
                // Signal available
                fired_signal = fired_id;
                event_id = EventsIo::event::SIGNAL;
            }
            else
            {
                // Unknown data source ready, this is not supposed to happen
                std::string error_msg("Internal error: An unregistered I/O channel became ready");
                throw EventsIoException(&error_msg, nullptr, nullptr);
            }
        }

        // Select the next event for processing
        ++current_event;
        if (current_event >= event_count)
        {
            pending_events = false;
        }
    }

    return event_id;
}

// @throws std::bad_alloc, EventsIoException
EventsIo::signal_type EventsIo::get_signal()
{
    const int sys_signal_id = fired_signal;
    fired_signal = 0;

    if (sys_signal_id != 0)
    {
        clear_pending_signal(sys_signal_id);
    }

    CoreIo::signal_type dm_signal = CoreIo::signal_type::SIGNAL_GENERIC;
    switch (sys_signal_id)
    {
        case SIGHUP:
            // fall-through
        case SIGINT:
            // fall-through
        case SIGTERM:
            dm_signal = CoreIo::signal_type::SIGNAL_EXIT;
            break;
        case SIGWINCH:
            dm_signal = CoreIo::signal_type::SIGNAL_WINDOW_SIZE;
            break;
        case SIGCHLD:
            dm_signal = CoreIo::signal_type::SIGNAL_CHILD_PROC;
            break;
        case SIGUSR1:
            dm_signal = CoreIo::signal_type::SIGNAL_DEBUG;
            break;
        default:
            // Unexpected signals ignored
            break;
    }

    return dm_signal;
}

// Selects the next one of the signals that were already pending when the signal events were registered
// for being reported by get_signal()
bool EventsIo::dequeue_signal() noexcept
{
    bool have_signal = false;
    for (int idx = 0; idx < SIGNALS_COUNT && !have_signal; ++idx)
    {
        if (sigismember(&queued_signals, SIGNALS[idx]) == 1)
        {
            static_cast<void> (sigdelset(&queued_signals, SIGNALS[idx]));
            fired_signal = SIGNALS[idx];
            have_signal = true;
        }
    }
    have_queued_signals = have_signal;
    return have_signal;
}

// kqueue only reports that a signal was generated. A blocked signal whose default action is not to ignore
// the signal remains pending, and would be reported again by the next instance, or delivered if the
// signal is unblocked later. Clearing it has the same effect as reading the signal from a signalfd on Linux.
void EventsIo::clear_pending_signal(const int sys_signal_id) noexcept
{
    sigset_t pending_mask;
    if (sigemptyset(&pending_mask) == 0 && sigpending(&pending_mask) == 0 &&
        sigismember(&pending_mask, sys_signal_id) == 1)
    {
        // The signal is pending, therefore sigwait() returns immediately
        sigset_t wait_mask;
        if (sigemptyset(&wait_mask) == 0 && sigaddset(&wait_mask, sys_signal_id) == 0)
        {
            int waited_signal_id = 0;
            static_cast<void> (sigwait(&wait_mask, &waited_signal_id));
        }
    }
}

uint32_t EventsIo::get_key_pressed()
{
    return key;
}

MouseEvent& EventsIo::get_mouse_action()
{
    return *mouse;
}

// @throws std::bad_alloc, EventsIoException
void EventsIo::read_events()
{
    // If there is space remaining in the buffer,
    // read data into the buffer.
    // If the buffer is full, it must be compacted or emptied by
    // calls to get_event_line()
    if (events_length < MAX_LINE_LENGTH)
    {
        size_t length = MAX_LINE_LENGTH - events_length;
        ssize_t read_count = 0;
        do
        {
            errno = 0;
            read_count = read(events_fd, &(events_buffer[events_length]), length);
        }
        while (read_count == -1 && errno == EINTR);
        if (read_count == 0)
        {
            events_eof = true;
        }
        else
        if (read_count == -1)
        {
            if (errno != EAGAIN)
            {
                std::string error_msg("Reading from the events channel failed");
                std::string debug_info("read(events_fd, ...) failed, errno=");
                debug_info += std::to_string(errno);
                throw EventsIoException(&error_msg, &debug_info, nullptr);
            }
        }
        else
        {
            // Indicate that more data has been made available and
            // should be checked for complete lines using prepare_line()
            data_pending = true;
            events_length += read_count;
        }
    }
}

// @throws std::bad_alloc, EventsIoException
void EventsIo::read_errors()
{
    ssize_t read_count = 0;
    do
    {
        errno = 0;
        read_count = read(error_fd, &(error_buffer[0]), ERROR_BUFFER_SIZE);
    }
    while (read_count == -1 && errno == EINTR);
    if (read_count == 0)
    {
        errors_eof = true;
    }
    else
    if (read_count == -1)
    {
        if (errno != EAGAIN)
        {
            std::string error_msg("Reading from the error channel failed");
            std::string debug_info("read(error_fd, ...) failed, errno=");
            debug_info += std::to_string(errno);
            throw EventsIoException(&error_msg, &debug_info, nullptr);
        }
    }
}

// @throws std::bad_alloc, EventsIoException
std::string* EventsIo::get_event_line()
{
    if (event_line == nullptr)
    {
        if (!data_pending)
        {
            read_events();
        }
        prepare_line();
    }

    line_pending = false;
    return event_line.get();
}

void EventsIo::free_event_line()
{
    event_line = nullptr;
}

// @throws std::bad_alloc, EventsIoException
bool EventsIo::prepare_line()
{
    if (!line_pending)
    {
        if (event_line != nullptr)
        {
            event_line = nullptr;
        }

        bool have_line = false;
        size_t event_end_pos = 0;
        // Check for new complete lines in the buffer
        char* input_data = events_buffer.get();
        for (size_t index = event_begin_pos; index < events_length; ++index)
        {
            if (input_data[index] == '\n')
            {
                have_line = true;
                event_end_pos = index + 1;
                break;
            }
            else
            if (input_data[index] == 0x1B)
            {
                input_data[index] = '?';
            }
        }

        if (have_line)
        {
            if (discard_line)
            {
                discard_line = false;
            }
            else
            {
                size_t event_length = event_end_pos - event_begin_pos - 1;
                if (event_length >= 1)
                {
                    if (input_data[event_begin_pos + event_length - 1] == '\r')
                    {
                        --event_length;
                    }
                }
                event_line = std::unique_ptr<std::string>(
                    new std::string(&(input_data[event_begin_pos]), event_length)
                );
                line_pending = true;
            }
            event_begin_pos = event_end_pos;
        }
        else
        {
            // Indicate that all available data has been searched for event lines
            // and more data needs to be read to find another event line
            data_pending = false;

            if (event_begin_pos > 0)
            {
                // No more lines in the buffer, compact buffer
                size_t src_index = event_begin_pos;
                size_t dst_index = 0;
                while (src_index < events_length)
                {
                    input_data[dst_index] = input_data[src_index];
                    ++src_index;
                    ++dst_index;
                }
                events_length = events_length - event_begin_pos;
                event_begin_pos = 0;
            }
            else
            if (events_length == MAX_LINE_LENGTH)
            {
                // Buffer is full, but no lines were found
                // Too long line, discard input
                event_begin_pos = 0;
                events_length = 0;
                discard_line = true;

                // Currently, a too long line is considered an error
                // If throwing the exception is removed, too long lines
                // will simply be discarded instead
                std::string error_msg("Event line exceeded maximum permitted length");
                throw EventsIoException(&error_msg, nullptr, nullptr);
            }
        }
    }

    return line_pending;
}

// Throws EventsIoException if rc is not equal to 0
// @throws EventsIoException
void EventsIo::checked_int_rc(int rc) const
{
    if (rc != 0)
    {
        throw EventsIoException();
    }
}

void EventsIo::cleanup() noexcept
{
    // Closing the file descriptors also removes them from the kqueue
    posix::close_fd(poll_fd);
    posix::close_fd(events_fd);
    posix::close_fd(error_fd);
    posix::close_fd(wakeup_fd[posix::PIPE_READ_SIDE]);
    posix::close_fd(wakeup_fd[posix::PIPE_WRITE_SIDE]);
    // stdin_fd is not closed
}
