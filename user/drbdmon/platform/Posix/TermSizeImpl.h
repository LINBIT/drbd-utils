#ifndef TERMSIZEIMPL_H
#define TERMSIZEIMPL_H

#include <default_types.h>
#include <terminal/TermSize.h>

extern "C"
{
    #include <sys/ioctl.h>
}

class TermSizeImpl : public TermSize
{
  public:
    TermSizeImpl();
    virtual ~TermSizeImpl() noexcept;
    TermSizeImpl(const TermSizeImpl& other) = default;
    TermSizeImpl(TermSizeImpl&& orig) = default;
    TermSizeImpl& operator=(const TermSizeImpl& other) = default;
    TermSizeImpl& operator=(TermSizeImpl&& orig) = default;

    virtual bool probe_terminal_size() noexcept override;
    virtual bool is_valid() const noexcept override;
    virtual uint16_t get_size_x() const noexcept override;
    virtual uint16_t get_size_y() const noexcept override;
  private:
    bool            valid       {false};
    struct winsize  term_size;
};


#endif /* TERMSIZEIMPL_H */
