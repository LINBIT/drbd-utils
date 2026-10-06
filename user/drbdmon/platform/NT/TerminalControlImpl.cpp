#include <platform/NT/TerminalControlImpl.h>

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
    const HANDLE console_in = GetStdHandle(STD_INPUT_HANDLE);
    const HANDLE console_out = GetStdHandle(STD_OUTPUT_HANDLE);
    {
        const bool mode_set = (GetConsoleMode(console_in, &orig_in_mode) != 0);
        if (!mode_set)
        {
            throw TerminalControl::Exception();
        }
        have_orig_in_mode = true;
    }

    {
        const bool mode_set = (GetConsoleMode(console_out, &orig_out_mode) != 0);
        if (!mode_set)
        {
            throw TerminalControl::Exception();
        }
        have_orig_out_mode = true;
    }

    {
        const bool mode_set = SetConsoleMode(
            console_in,
            ENABLE_MOUSE_INPUT | ENABLE_WINDOW_INPUT | ENABLE_EXTENDED_FLAGS
        ) == 1;
        if (!mode_set)
        {
            throw TerminalControl::Exception();
        }
    }

    {
        const bool mode_set = SetConsoleMode(
            console_out,
            ENABLE_PROCESSED_OUTPUT | ENABLE_VIRTUAL_TERMINAL_PROCESSING
        ) != 0;
        if (!mode_set)
        {
            throw TerminalControl::Exception();
        }
    }

    {
        // Display output is UTF-8 encoded. The output code page is a property of the console, which
        // may be shared with other processes, therefore the original code page is restored on exit.
        orig_out_cp = GetConsoleOutputCP();
        if (orig_out_cp == 0)
        {
            throw TerminalControl::Exception();
        }
        have_orig_out_cp = true;

        const bool cp_set = SetConsoleOutputCP(CP_UTF8) != 0;
        if (!cp_set)
        {
            throw TerminalControl::Exception();
        }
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
    bool restored_in = false;
    bool restored_out = false;
    bool restored_cp = false;
    if (have_orig_in_mode)
    {
        const HANDLE console_in = GetStdHandle(STD_INPUT_HANDLE);
        restored_in = SetConsoleMode(console_in, (orig_in_mode | ENABLE_EXTENDED_FLAGS)) != 0;
    }
    if (have_orig_out_mode)
    {
        const HANDLE console_out = GetStdHandle(STD_OUTPUT_HANDLE);
        restored_out = SetConsoleMode(console_out, orig_out_mode) != 0;
    }
    if (have_orig_out_cp)
    {
        restored_cp = SetConsoleOutputCP(orig_out_cp) != 0;
    }
    return (!have_orig_in_mode || restored_in) && (!have_orig_out_mode || restored_out) &&
           (!have_orig_out_cp || restored_cp);
}

void TerminalControlImpl::enableMouseNavigation(const bool enable)
{
    const HANDLE console = GetStdHandle(STD_INPUT_HANDLE);

    DWORD mode = 0;
    if (GetConsoleMode(console, &mode) != 0)
    {
        // ENABLE_MOUSE_INPUT on and ENABLE_QUICK_EDIT_MODE off for enabling mouse navigation,
        // and vice versa for disabling mouse navigation
        mode = (mode | ENABLE_MOUSE_INPUT | ENABLE_QUICK_EDIT_MODE | ENABLE_EXTENDED_FLAGS) ^
               (enable ? ENABLE_QUICK_EDIT_MODE : ENABLE_MOUSE_INPUT);
        SetConsoleMode(console, mode);
    }
}
