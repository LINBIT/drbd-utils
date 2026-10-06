#include <platform/NT/TermSizeImpl.h>
#include <bounds.h>

extern "C"
{
    #include <windows.h>
}

static constexpr uint16_t MAX_TERMINAL_SIZE = ~static_cast<uint16_t> (0);

TermSizeImpl::TermSizeImpl()
{
}

TermSizeImpl::~TermSizeImpl() noexcept
{
}

bool TermSizeImpl::probe_terminal_size() noexcept
{
    valid = false;
    HANDLE stdout_handle = GetStdHandle(STD_OUTPUT_HANDLE);
    if (stdout_handle != INVALID_HANDLE_VALUE && stdout_handle != nullptr)
    {
        CONSOLE_SCREEN_BUFFER_INFO term_info;
        const BOOL info_rc = GetConsoleScreenBufferInfo(stdout_handle, &term_info);
        if (info_rc != 0)
        {
            size_x = static_cast<uint16_t> (
                bounds(1, term_info.srWindow.Right - term_info.srWindow.Left + 1, static_cast<int> (MAX_TERMINAL_SIZE))
            );
            size_y = static_cast<uint16_t> (
                bounds(1, term_info.srWindow.Bottom - term_info.srWindow.Top + 1, static_cast<int> (MAX_TERMINAL_SIZE))
            );
            valid = true;
        }
    }
    return valid;
}

bool TermSizeImpl::is_valid() const noexcept
{
    return valid;
}

uint16_t TermSizeImpl::get_size_x() const noexcept
{
    return size_x;
}

uint16_t TermSizeImpl::get_size_y() const noexcept
{
    return size_y;
}
