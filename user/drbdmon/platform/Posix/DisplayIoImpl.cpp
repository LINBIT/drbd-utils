#include <platform/Posix/DisplayIoImpl.h>
#include <platform/Posix/AnsiControl.h>

#include <cstdarg>
#include <algorithm>
#include <new>

extern "C"
{
    #include <unistd.h>
    #include <errno.h>
    #include <sched.h>
}

const uint32_t DisplayIoImpl::MAX_YIELD_LOOP        = 10;

DisplayIoImpl::DisplayIoImpl(const int init_output_fd):
    output_fd(init_output_fd)
{
}

DisplayIoImpl::~DisplayIoImpl() noexcept
{
}

/**
 * Collects data for output to the output_fd file descriptor
 *
 * The data is not written to the file descriptor until the next flush() call.
 *
 * @param buffer The data to collect for output
 * @param write_length Length of the data in the (possibly larger) buffer
 */
void DisplayIoImpl::write_buffer(const char* const buffer, const size_t write_length) const noexcept
{
    if (write_length >= 1)
    {
        ScreenBuffer* const screen_buffer = screen_buffer_mgr.get();
        if (screen_buffer != nullptr)
        {
            screen_buffer->apply(buffer, write_length);
        }
        else
        {
            try
            {
                output_buffer.insert(output_buffer.end(), buffer, buffer + write_length);
            }
            catch (std::bad_alloc&)
            {
                // Out of memory, write whatever had been collected so far, then write the current data
                // directly, so that the display keeps working, although it may flicker
                write_fd(output_buffer.data(), output_buffer.size());
                output_buffer.clear();
                write_fd(buffer, write_length);
            }

            if (output_buffer.size() >= MAX_OUTPUT_BUFFER_SIZE)
            {
                // Guard against unbounded growth of the output buffer
                write_fd(output_buffer.data(), output_buffer.size());
                output_buffer.clear();
            }
        }
    }
}

/**
 * Writes all collected data to the output_fd file descriptor
 */
void DisplayIoImpl::flush() const noexcept
{
    if (frame_level >= 1)
    {
        // A display update is still being generated, transferring it now would show
        // a partially updated screen
        return;
    }

    ScreenBuffer* const screen_buffer = screen_buffer_mgr.get();
    if (screen_buffer != nullptr)
    {
        try
        {
            screen_buffer->render(output_buffer);
        }
        catch (std::bad_alloc&)
        {
            // Out of memory, the update sequence is incomplete. Discard it and update the entire
            // terminal on the next flush() call.
            output_buffer.clear();
            screen_buffer->invalidate();
        }
    }
    if (!output_buffer.empty())
    {
        // Ask the terminal not to present any of the intermediate states of the update.
        // The actual update is transferred by a single write() call, but a terminal that
        // supports synchronized output then also refrains from rendering a frame in the middle
        // of processing it.
        write_fd(AnsiControl::ANSI_SYNC_BEGIN.c_str(), AnsiControl::ANSI_SYNC_BEGIN.length());
        write_fd(output_buffer.data(), output_buffer.size());
        write_fd(AnsiControl::ANSI_SYNC_END.c_str(), AnsiControl::ANSI_SYNC_END.length());
        output_buffer.clear();
    }
}

/**
 * Writes data to the output_fd file descriptor
 *
 * Write attempts that fail temporarily or are only partially successful are retried until
 * all the data has been written.
 *
 * @param buffer The data to write
 * @param write_length Length of the data in the (possibly larger) buffer
 */
void DisplayIoImpl::write_fd(const char* const buffer, const size_t write_length) const noexcept
{
    const char* pos = buffer;
    size_t length = write_length;
    uint32_t loop_guard {0};
    ssize_t written {0};
    while (length > 0)
    {
        // Repeat temporarily failing write() calls until the entire contents of the buffer have been written
        errno = 0;
        written = write(output_fd, static_cast<const void*> (pos), length);
        if (written > 0)
        {
            pos += written;
            length -= written;
            loop_guard = 0;
        }
        else
        if (written == -1 && (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR))
        {
            break;
        }

        if (written <= 0)
        {
            if (loop_guard < MAX_YIELD_LOOP)
            {
                // Attempt to yield to other processes before retrying
                static_cast<void> (sched_yield());
                ++loop_guard;
            }
            else
            {
                // If yielding to other processes did not lead to any progress,
                // suspend for a while
                static_cast<void> (nanosleep(&write_retry_delay, nullptr));
            }
        }
    }
}
