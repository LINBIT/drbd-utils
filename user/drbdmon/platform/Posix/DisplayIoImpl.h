#ifndef DISPLAYIOIMPL_H
#define DISPLAYIOIMPL_H

#include <terminal/DisplayIo.h>
#include <default_types.h>
#include <terminal/ScreenBuffer.h>
#include <string>
#include <cstring>
#include <memory>
#include <vector>

extern "C"
{
    #include <time.h>
}

class DisplayIoImpl : public DisplayIo
{
  public:
    static const uint32_t MAX_YIELD_LOOP;

    DisplayIoImpl(const int init_output_fd);
    virtual ~DisplayIoImpl() noexcept;

    virtual void write_buffer(const char* buffer, const size_t write_length) const noexcept override;

    // Transfers everything that was collected by the write_* methods to the output_fd file descriptor.
    // Output is collected until this method is called, so that a complete display update is transferred
    // to the terminal by a single write() system call, which avoids the terminal rendering
    // partially updated screens.
    virtual void flush() const noexcept override;

  protected:
    virtual void write_fd(const char* const buffer, const size_t write_length) const noexcept override;

  private:
    const int output_fd;

    // 20 ms delay
    struct timespec write_retry_delay {0, 20000000};
};

#endif /* DISPLAYIOIMPL_H */
