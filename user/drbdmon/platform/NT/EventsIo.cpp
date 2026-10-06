#include <platform/NT/EventsIo.h>
#include <platform/NT/EventsSourceSpawner.h>
#include <platform/NT/winnt_utils.h>
#include <algorithm>
#include <cstring>

static constexpr WORD NT_MOUSE_EVENT = MOUSE_EVENT;
#undef MOUSE_EVENT

const size_t EventsIo::MAX_LINE_LENGTH      = 1024;
const size_t EventsIo::EVENTS_BUFFER_SIZE   = 1024 * 1024;
const size_t EventsIo::ERROR_BUFFER_SIZE    = 1024;

// An incomplete line that remains in the buffer is always shorter than MAX_LINE_LENGTH,
// which leaves space in the buffer for the next read operation
static_assert(EventsIo::EVENTS_BUFFER_SIZE > EventsIo::MAX_LINE_LENGTH, "Events buffer too small");

EventsIo::EventsIo(EventsSource& evt_source)
{
    EventsSourceSpawner* const spawner = dynamic_cast<EventsSourceSpawner*> (&evt_source);
    events_pipe = spawner->get_events_pipe();
    errors_pipe = spawner->get_errors_pipe();

    events_buffer_mgr = std::unique_ptr<char[]>(new char[EVENTS_BUFFER_SIZE]);
    events_buffer = events_buffer_mgr.get();
    errors_buffer_mgr = std::unique_ptr<char[]>(new char[ERROR_BUFFER_SIZE]);
    errors_buffer = errors_buffer_mgr.get();

    events_io_state_mgr = std::unique_ptr<OVERLAPPED>(new OVERLAPPED);
    {
        OVERLAPPED* const events_io_state = events_io_state_mgr.get();
        ZeroMemory(events_io_state, sizeof (*events_io_state));
    }
    errors_io_state_mgr = std::unique_ptr<OVERLAPPED>(new OVERLAPPED);
    {
        OVERLAPPED* const errors_io_state = errors_io_state_mgr.get();
        ZeroMemory(errors_io_state, sizeof (*errors_io_state));
    }

    // Initialize the I/O completion port
    io_port = CreateIoCompletionPort(INVALID_HANDLE_VALUE, nullptr, 0, 0);
    if (io_port == nullptr)
    {
        std::string error_msg("IOCP initialization failed");
        std::string debug_info("CreateIoCompletionPort call failed, error code = ");
        const DWORD error_code = GetLastError();
        debug_info += std::to_string(static_cast<unsigned long> (error_code));
        throw EventsIoException(&error_msg, &debug_info, nullptr);
    }

    // Associate the pipes with the I/O completion port
    {
        HANDLE result = CreateIoCompletionPort(events_pipe, io_port, events_key, 0);
        if (result == nullptr)
        {
            std::string error_msg("Events pipe registration failed");
            std::string debug_info("CreateIoCompletionPort call failed, error code = ");
            const DWORD error_code = GetLastError();
            debug_info += std::to_string(static_cast<unsigned long> (error_code));

            winnt::safe_close_handle_ptr(&io_port);
            throw EventsIoException(&error_msg, &debug_info, nullptr);
        }
    }
    {
        HANDLE result = CreateIoCompletionPort(errors_pipe, io_port, errors_key, 0);
        if (result == nullptr)
        {
            std::string error_msg("Error pipe registration failed");
            std::string debug_info("CreateIoCompletionPort call failed, error code = ");
            const DWORD error_code = GetLastError();
            debug_info += std::to_string(static_cast<unsigned long> (error_code));

            winnt::safe_close_handle_ptr(&io_port);
            throw EventsIoException(&error_msg, &debug_info, nullptr);
        }
    }

    console_in = GetStdHandle(STD_INPUT_HANDLE);
    console_out = GetStdHandle(STD_OUTPUT_HANDLE);

    shutdown_evt = CreateEventA(nullptr, TRUE, FALSE, nullptr);
    if (shutdown_evt == nullptr)
    {
        std::string error_msg("Shutdown event creation failed");
        std::string debug_info("CreateEventA call failed, error code = ");
        const DWORD error_code = GetLastError();
        debug_info += std::to_string(static_cast<unsigned long> (error_code));

        winnt::safe_close_handle_ptr(&io_port);
        throw EventsIoException(&error_msg, &debug_info, nullptr);
    }

    try
    {
        console_thread = std::thread(&EventsIo::run_console_input_worker, this);
    }
    catch (std::exception&)
    {
        winnt::safe_close_handle_ptr(&io_port);
        winnt::safe_close_handle_ptr(&shutdown_evt);

        std::string error_msg("Console input worker thread initialization failed");
        throw EventsIoException(&error_msg, nullptr, nullptr);
    }
}

EventsIo::~EventsIo() noexcept
{
    // Shut down the console thread
    {
        std::unique_lock<std::mutex> lock(console_lock);
        shutdown_console_worker = true;
        SetEvent(shutdown_evt);
        {
            unblock_console_worker();
        }
    }
    if (console_thread.joinable())
    {
        console_thread.join();
    }

    winnt::safe_close_handle_ptr(&shutdown_evt);

    // Pipe handles are owned by the EventsSourceSpawner, which will also close them on destruction

    if (wait_events_io)
    {
        CancelIoEx(events_pipe, nullptr);
    }

    if (wait_errors_io)
    {
        CancelIoEx(errors_pipe, nullptr);
    }

    while (wait_events_io || wait_errors_io)
    {
        DWORD bytes_read = 0;
        ULONG_PTR op_key = 0;
        OVERLAPPED* op_io_state = nullptr;
        GetQueuedCompletionStatus(
            io_port,
            &bytes_read,
            &op_key,
            &op_io_state,
            INFINITE
        );
        if (op_io_state != nullptr)
        {
            if (op_key == events_key)
            {
                wait_events_io = false;
            }
            else
            if (op_key == errors_key)
            {
                wait_errors_io = false;
            }
        }
    }

    winnt::safe_close_handle_ptr(&io_port);
}

// @throws std::bad_alloc, EventsIoException
CoreIo::event EventsIo::wait_event(IntervalTimer& iv_timer)
{
    EventsIo::event event_id = CoreIo::event::NONE;

    // If data is available in the buffer, look for event lines
    // This check is turned off by prepare_line() if all the available
    // data has been searched and more data must be read to find another
    // event lines
    // This check is turned back on whenever more data is available
    if (data_pending)
    {
        if (prepare_line())
        {
            event_id = CoreIo::event::EVENT_LINE;
        }
    }

    if (console_blocked)
    {
        std::unique_lock<std::mutex> lock(console_lock);
        unblock_console_worker();
    }

    while (event_id == CoreIo::event::NONE)
    {
        if (!wait_events_io)
        {
            wait_events_io = submit_read_op(
                &events_pipe,
                events_io_state_mgr.get(),
                events_buffer,
                EVENTS_BUFFER_SIZE,
                events_length
            );
        }

        if (!wait_errors_io)
        {
            wait_errors_io = submit_read_op(
                &errors_pipe,
                errors_io_state_mgr.get(),
                errors_buffer,
                ERROR_BUFFER_SIZE,
                0
            );
        }

        bool use_timeout = iv_timer.is_armed();
        const DWORD io_timeout = use_timeout ? static_cast<DWORD> (iv_timer.remaining_duration()) : INFINITE;

        DWORD bytes_read = 0;
        ULONG_PTR op_key = 0;
        OVERLAPPED* op_io_state = nullptr;
        BOOL port_rc = GetQueuedCompletionStatus(
            io_port,
            &bytes_read,
            &op_key,
            &op_io_state,
            io_timeout
        );
        if (port_rc != 0)
        {
            if (op_key == events_key)
            {
                // Events source wrote to stdout (DRBD event data)
                wait_events_io = false;

                data_pending = true;
                events_length += bytes_read;

                if (prepare_line())
                {
                    event_id = CoreIo::event::EVENT_LINE;
                }
            }
            else
            if (op_key == errors_key)
            {
                // Events source wrote to stderr
                wait_errors_io = false;

                std::string error_msg("The events source wrote to the stderr channel");
                throw EventsIoException(&error_msg, nullptr, nullptr);
            }
            else
            if (op_key == console_key)
            {
                // Console input posted
                std::unique_lock<std::mutex> lock(console_lock);
                if (key_code == KeyCodes::NONE)
                {
                    unblock_console_worker();
                }
                else
                {
                    event_id = CoreIo::event::STDIN;
                    // Resume the console worker thread on the next wait_event invocation
                    console_blocked = true;
                }
            }
            else
            if (op_key == term_size_key)
            {
                // Console input posted
                std::unique_lock<std::mutex> lock(console_lock);
                event_id = CoreIo::event::SIGNAL;

                // Resume the console worker thread on the next wait_event invocation
                console_blocked = true;
            }
            else
            if (op_key == wakeup_key)
            {
                // Thread-wakeup posted
                event_id = CoreIo::event::WAKEUP;
            }
            else
            if (op_key == console_error_key)
            {
                std::string error_msg("The console input thread exited due to an error");
                throw EventsIoException(&error_msg, nullptr, nullptr);
            }
            else
            {
                std::string error_msg("Implementation error: An unhandled key was posted to the completion port");
                throw EventsIoException(&error_msg, nullptr, nullptr);
            }
        }
        else
        {
            // Failed GetQueuedCompletionStatus
            if (op_io_state == nullptr)
            {
                const DWORD error_code = GetLastError();
                if (error_code == WAIT_TIMEOUT)
                {
                    // I/O timeout
                    event_id = CoreIo::event::TIMEOUT;
                }
            }
            else
            {
                const DWORD error_code = GetLastError();
                if (op_key == events_key)
                {
                    wait_events_io = false;
                    if (error_code == ERROR_HANDLE_EOF || error_code == ERROR_BROKEN_PIPE)
                    {
                        std::string error_msg("The events source closed its stdout pipe");
                        throw EventsIoException(&error_msg, nullptr, nullptr);
                    }
                }
                else
                if (op_key == errors_key)
                {
                    wait_errors_io = false;
                    if (error_code == ERROR_HANDLE_EOF || error_code == ERROR_BROKEN_PIPE)
                    {
                        std::string error_msg("The events source closed its stderr pipe");
                        throw EventsIoException(&error_msg, nullptr, nullptr);
                    }
                }
            }
        }
    }

    return event_id;
}

bool EventsIo::submit_read_op(
    HANDLE*         op_handle_ptr,
    OVERLAPPED*     op_io_state,
    char* const     op_read_buffer,
    size_t          op_read_buffer_size,
    size_t          op_read_offset
)
{
    bool submitted = false;
    if (op_read_offset < op_read_buffer_size)
    {
        char* const read_offset = &op_read_buffer[op_read_offset];
        const size_t read_length = op_read_buffer_size - op_read_offset;
        const BOOL result = ReadFile(
            *op_handle_ptr,
            read_offset,
            read_length,
            nullptr,
            op_io_state
        );
        if (result == 0)
        {
            const DWORD error_id = GetLastError();
            if (error_id == ERROR_IO_PENDING)
            {
                submitted = true;
            }
            else
            {
                std::string error_msg;
                if (error_id == ERROR_HANDLE_EOF || error_id == ERROR_BROKEN_PIPE)
                {
                    error_msg = "EOF while piping data from the events source";
                }
                else
                {
                    error_msg = "I/O error while piping data from the events source";
                }
                throw EventsIoException(&error_msg, nullptr, nullptr);
            }
        }
        else
        {
            submitted = true;
        }
    }
    else
    {
        std::string error_msg("Implementation error: zero size or negative size requested in submit_read_op");
        throw EventsIoException(&error_msg, nullptr, nullptr);
    }
    return submitted;
}

void EventsIo::wakeup_wait() noexcept
{
    PostQueuedCompletionStatus(io_port, 1, wakeup_key, nullptr);
}

// @throws std::bad_alloc, EventsIoException
bool EventsIo::prepare_line()
{
    if (!line_pending)
    {
        event_line = nullptr;

        char* const input_data = events_buffer;
        while (!line_pending && scan_pos < events_length)
        {
            // Search for the end of the line. Unless the remainder of a too long line is being discarded,
            // the search does not extend beyond the maximum line length.
            const size_t scan_limit = discard_line ?
                events_length : std::min(events_length, event_begin_pos + MAX_LINE_LENGTH);
            bool have_line = false;
            while (!have_line && scan_pos < scan_limit)
            {
                if (input_data[scan_pos] == '\n')
                {
                    have_line = true;
                }
                else
                if (input_data[scan_pos] == 0x1B)
                {
                    input_data[scan_pos] = '?';
                }
                ++scan_pos;
            }

            if (have_line)
            {
                if (discard_line)
                {
                    discard_line = false;
                }
                else
                {
                    size_t event_length = scan_pos - event_begin_pos - 1;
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
                event_begin_pos = scan_pos;
            }
            else
            if (discard_line)
            {
                // No end of line yet, discard the input that was searched
                event_begin_pos = scan_pos;
            }
            else
            if (scan_pos - event_begin_pos == MAX_LINE_LENGTH)
            {
                // No end of line within the maximum line length, discard input up to the next end of line
                discard_line = true;

                // Currently, a too long line is considered an error
                // If throwing the exception is removed, too long lines
                // will simply be discarded instead
                std::string error_msg("Event line exceeded maximum permitted length");
                throw EventsIoException(&error_msg, nullptr, nullptr);
            }
        }

        if (!line_pending)
        {
            // Indicate that all available data has been searched for event lines
            // and more data needs to be read to find another event line
            data_pending = false;

            if (event_begin_pos > 0)
            {
                // Move the incomplete line, which is shorter than MAX_LINE_LENGTH, to the start of the buffer
                const size_t remaining_length = events_length - event_begin_pos;
                std::memmove(input_data, &(input_data[event_begin_pos]), remaining_length);
                events_length = remaining_length;
                scan_pos -= event_begin_pos;
                event_begin_pos = 0;
            }
        }
    }

    return line_pending;
}

std::string* EventsIo::get_event_line()
{
    if (event_line == nullptr)
    {
        prepare_line();
    }
    line_pending = false;
    return event_line.get();
}

void EventsIo::free_event_line()
{
    event_line = nullptr;
}

uint32_t EventsIo::get_key_pressed()
{
    return key_code;
}

MouseEvent& EventsIo::get_mouse_action()
{
    return mouse_evt;
}

// @throws std::bad_alloc, EventsIoException
CoreIo::signal_type EventsIo::get_signal()
{
    return CoreIo::signal_type::SIGNAL_WINDOW_SIZE;
}

void EventsIo::run_console_input_worker()
{
    try
    {
        HANDLE local_stdin = GetStdHandle(STD_INPUT_HANDLE);

        HANDLE wait_handles[2];
        wait_handles[0] = shutdown_evt;
        wait_handles[1] = local_stdin;

        std::unique_ptr<InputKeyDecoder> key_decoder_mgr(new InputKeyDecoder());
        InputKeyDecoder& key_decoder = *key_decoder_mgr;

        std::unique_lock<std::mutex> loop_lock(console_lock);
        while (!shutdown_console_worker)
        {
            loop_lock.unlock();

            DWORD wait_rc = WaitForMultipleObjects(2, wait_handles, FALSE, INFINITE);
            if (wait_rc != WAIT_FAILED)
            {
                if (wait_rc == WAIT_OBJECT_0 + 1)
                {
                    // Console input pending
                    WORD repeat_count = 1;
                    DWORD events_read = 0;
                    BOOL read_rc = ReadConsoleInputW(console_in, &console_input, 1, &events_read);
                    if (read_rc != 0)
                    {
                        if (events_read >= 1)
                        {
                            if (console_input.EventType == KEY_EVENT)
                            {
                                const std::uint32_t local_key_code =
                                    key_decoder.decode(console_input.Event.KeyEvent);

                                repeat_count = local_key_code == KeyCodes::NONE ?
                                    0 : console_input.Event.KeyEvent.wRepeatCount;

                                std::unique_lock<std::mutex> lock(console_lock);
                                key_code = local_key_code;
                                post_console_event(console_key, lock);
                            }
                            else
                            if (console_input.EventType == NT_MOUSE_EVENT)
                            {
                                std::unique_lock<std::mutex> lock(console_lock);
                                decode_mouse_event(console_input.Event.MouseEvent);
                                key_code = KeyCodes::MOUSE_EVENT;
                                post_console_event(console_key, lock);
                            }
                            else
                            if (console_input.EventType == WINDOW_BUFFER_SIZE_EVENT)
                            {
                                std::unique_lock<std::mutex> lock(console_lock);
                                post_console_event(term_size_key, lock);
                            }
                        }
                    }
                    else
                    {
                        std::string error_msg("Cannot read console input");
                        std::string debug_msg("ReadConsoleInputW call failed");
                        throw EventsIoException(&error_msg, &debug_msg, nullptr);
                    }

                    while (repeat_count > 1)
                    {
                        std::unique_lock<std::mutex> lock(console_lock);
                        if (shutdown_console_worker)
                        {
                            break;
                        }
                        post_console_event(console_key, lock);

                        --repeat_count;
                    }
                }
            }
            else
            {
                std::string error_msg("The console input thread failed due to an internal error");
                std::string debug_msg("WaitForMultipleObjects call failed");
                throw EventsIoException(&error_msg, &debug_msg, nullptr);
            }
            loop_lock.lock();
        }
        // loop_lock unlocks when it goes out of scope
    }
    catch (std::exception&)
    {
        std::unique_lock<std::mutex> lock(console_lock);
        post_console_event(console_error_key, lock);
    }
}

void EventsIo::decode_mouse_event(MOUSE_EVENT_RECORD& record)
{
    std::uint16_t offset_x = 0;
    std::uint16_t offset_y = 0;
    CONSOLE_SCREEN_BUFFER_INFO console_info;
    BOOL rc = GetConsoleScreenBufferInfo(console_out, &console_info);
    if (rc != 0)
    {
        offset_x = console_info.srWindow.Left;
        offset_y = console_info.srWindow.Top;
    }
    mouse_evt.coord_column = static_cast<std::uint16_t> (
        (offset_x <= record.dwMousePosition.X ? record.dwMousePosition.X - offset_x : 0) + 1
    );
    mouse_evt.coord_row = static_cast<std::uint16_t> (
        (offset_y <= record.dwMousePosition.Y ? record.dwMousePosition.Y - offset_y : 0) + 1
    );

    const bool record_button_1_down = (record.dwButtonState & FROM_LEFT_1ST_BUTTON_PRESSED) != 0;
    const bool record_button_2_down = (record.dwButtonState & FROM_LEFT_2ND_BUTTON_PRESSED) != 0;
    const bool record_button_3_down = (record.dwButtonState & RIGHTMOST_BUTTON_PRESSED) != 0;

    bool record_button_down = false;
    bool saved_button_down = false;

    if ((record.dwEventFlags & MOUSE_WHEELED) != 0)
    {
        const SHORT delta = static_cast<SHORT> (HIWORD(record.dwButtonState));
        mouse_evt.event = delta < 0 ? MouseEvent::event_id::SCROLL_DOWN : MouseEvent::event_id::SCROLL_UP;
        mouse_evt.button = MouseEvent::button_id::NONE;
    }
    else
    {
        mouse_evt.button = MouseEvent::button_id::NONE;
        if (record_button_1_down != saved_button_1_down)
        {
            mouse_evt.button    = MouseEvent::button_id::BUTTON_01;
            record_button_down  = record_button_1_down;
            saved_button_down   = saved_button_1_down;
            saved_button_1_down = record_button_1_down;
        }
        else
        if (record_button_2_down != saved_button_2_down)
        {
            mouse_evt.button    = MouseEvent::button_id::BUTTON_02;
            record_button_down  = record_button_2_down;
            saved_button_down   = saved_button_2_down;
            saved_button_2_down = record_button_2_down;
        }
        else
        if (record_button_3_down != saved_button_3_down)
        {
            mouse_evt.button    = MouseEvent::button_id::BUTTON_03;
            record_button_down  = record_button_3_down;
            saved_button_down   = saved_button_3_down;
            saved_button_3_down = record_button_3_down;
        }

        if (record_button_down != saved_button_down)
        {
            mouse_evt.event = record_button_down ? MouseEvent::MOUSE_DOWN : MouseEvent::MOUSE_RELEASE;
        }
        else
        {
            mouse_evt.event = MouseEvent::MOUSE_MOVE;
        }
    }
}

// Caller must hold console_lock through lock
void EventsIo::post_console_event(const ULONG_PTR key, std::unique_lock<std::mutex>& lock)
{
    if (!shutdown_console_worker)
    {
        PostQueuedCompletionStatus(io_port, 1, key, nullptr);
        console_signal = false;
        while (!console_signal && !shutdown_console_worker)
        {
            console_sched.wait(lock);
        }
    }
}

// Caller must hold console_lock
void EventsIo::unblock_console_worker()
{
    console_blocked = false;
    console_signal = true;
    console_sched.notify_all();
}
