#include <platform/Posix/TerminalControlImpl.h>
#include <platform/Posix/AnsiControl.h>
#include <thread>

extern "C"
{
    #include <unistd.h>
    #include <errno.h>
}

static constexpr std::chrono::milliseconds  WRITE_REPEAT_WAIT       {20};
static constexpr std::uint32_t              MAX_WRITE_REPEAT_LOOP   {10};

TerminalControlImpl::TerminalControlImpl()
{
}

TerminalControlImpl::~TerminalControlImpl() noexcept
{
    restore_terminal_impl();
}

// @throws TerminalControl::Exception
void TerminalControlImpl::adjust_terminal()
{
    // Store current terminal settings
    bool mode_set = (tcgetattr(STDIN_FILENO, &orig_termios) == 0);
    if (!mode_set)
    {
        throw TerminalControl::Exception();
    }
    have_orig_termios = true;

    struct termios adjusted_termios;
    adjusted_termios = orig_termios;

    // Non-canonical input without echo
    tcflag_t flags_on = ISIG;
    tcflag_t flags_off = ICANON | ECHO | ECHONL;
    adjusted_termios.c_lflag |= flags_on;
    adjusted_termios.c_lflag = (adjusted_termios.c_lflag | flags_off) ^ flags_off;

    mode_set = (tcsetattr(STDIN_FILENO, TCSANOW, &adjusted_termios) == 0);
    if (!mode_set)
    {
        throw TerminalControl::Exception();
    }
}

// @throws TerminalControl::Exception
void TerminalControlImpl::restore_terminal()
{
    const bool success_flag = restore_terminal_impl();
    if (!success_flag)
    {
        throw TerminalControl::Exception();
    }
}

bool TerminalControlImpl::restore_terminal_impl() noexcept
{
    bool restored = false;
    if (have_orig_termios)
    {
        // Restore original terminal settings
        restored = (tcsetattr(STDIN_FILENO, TCSANOW, &orig_termios) == 0);
    }
    return !have_orig_termios || restored;
}

void TerminalControlImpl::enableMouseNavigation(const bool enable)
{
    const std::string& ctl_seq = enable ? AnsiControl::ANSI_MOUSE_ON : AnsiControl::ANSI_MOUSE_OFF;
    size_t length = ctl_seq.length();

    std::uint32_t loop_guard {0};
    const char* const buffer = ctl_seq.c_str();
    const char* pos = buffer;
    ssize_t written = 0;
    while (loop_guard < MAX_WRITE_REPEAT_LOOP && length > 0)
    {
        errno = 0;
        written = write(STDOUT_FILENO, static_cast<const void*> (pos), length);
        if (written > 0)
        {
            pos += written;
            length -= written;
        }
        else
        if (written == -1 && (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR))
        {
            break;
        }

        if (written <= 0)
        {
            std::this_thread::sleep_for(WRITE_REPEAT_WAIT);
        }
        ++loop_guard;
    }
}
