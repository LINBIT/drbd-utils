#ifndef NT_TERMINALCONTROLIMPL_H
#define NT_TERMINALCONTROLIMPL_H

#include <default_types.h>
#include <terminal/TerminalControl.h>

extern "C"
{
    #include <windows.h>
}

class TerminalControlImpl : public TerminalControl
{
  public:
    TerminalControlImpl();
    virtual ~TerminalControlImpl() noexcept override;

    // @throws TerminalControl::Exception
    virtual void adjust_terminal() override;
    // @throws TerminalControl::Exception
    virtual void restore_terminal() override;

    virtual void enableMouseNavigation(const bool enable) override;

  private:
    bool    have_orig_in_mode   {false};
    bool    have_orig_out_mode  {false};
    bool    have_orig_out_cp    {false};
    DWORD   orig_in_mode        {0};
    DWORD   orig_out_mode       {0};
    UINT    orig_out_cp         {0};

    bool restore_terminal_impl() noexcept;
};

#endif /* NT_TERMINALCONTROLIMPL_H */
