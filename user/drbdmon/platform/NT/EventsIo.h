#ifndef EVENTSIO_H
#define EVENTSIO_H

#include <cstddef>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <thread>
#include <string>
#include <mutex>
#include <condition_variable>

#include <EventsSource.h>
#include <terminal/KeyCodes.h>
#include <terminal/MouseEvent.h>
#include <platform/NT/InputKeyDecoder.h>
#include <CoreIo.h>
#include <EventsIoWakeup.h>

extern "C"
{
    #include <windows.h>
}

// @throws std::bad_alloc, std::system_error, EventsIoException
class EventsIo : public CoreIo, public EventsIoWakeup
{
  public:
    static const size_t MAX_LINE_LENGTH;
    static const size_t EVENTS_BUFFER_SIZE;
    static const size_t ERROR_BUFFER_SIZE;

    std::mutex                  console_lock;
    std::condition_variable     console_sched;
    // Console thread signal flag (to be used with the condition variable)
    bool                        console_signal      {false};
    // Flag indicating that the console thread needs to be signaled to continue
    bool                        console_blocked     {false};

    ULONG_PTR           events_key          {1};
    ULONG_PTR           errors_key          {2};
    ULONG_PTR           wakeup_key          {3};
    ULONG_PTR           console_key         {4};
    ULONG_PTR           term_size_key       {5};
    ULONG_PTR           console_error_key   {6};

    HANDLE              events_pipe     {INVALID_HANDLE_VALUE};
    HANDLE              errors_pipe     {INVALID_HANDLE_VALUE};

    HANDLE              io_port         {INVALID_HANDLE_VALUE};
    HANDLE              console_in      {INVALID_HANDLE_VALUE};
    HANDLE              console_out     {INVALID_HANDLE_VALUE};
    HANDLE              shutdown_evt    {INVALID_HANDLE_VALUE};

    std::unique_ptr<char[]>     events_buffer_mgr;
    std::unique_ptr<char[]>     errors_buffer_mgr;
    char*                       events_buffer           {nullptr};
    char*                       errors_buffer           {nullptr};

    std::unique_ptr<OVERLAPPED> events_io_state_mgr;
    std::unique_ptr<OVERLAPPED> errors_io_state_mgr;

    std::thread         console_thread;
    INPUT_RECORD        console_input;

    explicit EventsIo(EventsSource& evt_source);
    virtual ~EventsIo() noexcept;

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
    bool    discard_line    {false};
    bool    line_pending    {false};
    bool    data_pending    {false};

    size_t  event_begin_pos {0};
    // Position up to which the data in the buffer has already been searched for the end of a line
    size_t  scan_pos        {0};
    size_t  events_length   {0};

    bool    wait_events_io  {false};
    bool    wait_errors_io  {false};

    std::unique_ptr<std::string> event_line;

    bool            shutdown_console_worker {false};

    std::uint32_t   key_code    {KeyCodes::NONE};
    MouseEvent      mouse_evt;
    bool            saved_button_1_down     {false};
    bool            saved_button_2_down     {false};
    bool            saved_button_3_down     {false};

    bool submit_read_op(
        HANDLE*         op_handle_ptr,
        OVERLAPPED*     op_io_state,
        char* const     op_read_buffer,
        size_t          op_read_buffer_size,
        size_t          op_read_offset
    );

    // @throws std::bad_alloc, EventsIoException
    bool prepare_line();

    void run_console_input_worker();

    void decode_mouse_event(MOUSE_EVENT_RECORD& record);

    void post_console_event(const ULONG_PTR key, std::unique_lock<std::mutex>& lock);
    void unblock_console_worker();
};

#endif // EVENTSIO_H
