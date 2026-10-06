#ifndef SUBPROCESSNT_H
#define SUBPROCESSNT_H

#include <default_types.h>
#include <new>
#include <memory>
#include <mutex>
#include <atomic>
#include <stdexcept>
#include <thread>
#include <VList.h>
#include <Once.h>
#include <subprocess/CmdLine.h>
#include <subprocess/SubProcess.h>
#include <subprocess/SubProcessObserver.h>

extern "C"
{
    #ifndef NOMINMAX
        #define NOMINMAX
    #endif
    #include <windows.h>
    #include <processthreadsapi.h>
    #include <synchapi.h>
    #include <processenv.h>
}

class SubProcessNt : public SubProcess
{
  public:
    static const DWORD  OUT_BUFFER_SIZE;
    static const DWORD  IN_BUFFER_SIZE;

    static const size_t BUFFER_CAP[];
    static const size_t BUFFER_CAP_SIZE;

    static std::unique_ptr<char[]>      env_base;
    static size_t                       env_base_size;
    static Once                         env_init;

    static void env_init_impl();
    static const std::function<void()>  env_init_func;

    SubProcessNt(SubProcessObserver* const observer_ref);
    virtual ~SubProcessNt() noexcept;

    // @throws SubProcess::Exception
    virtual uint64_t get_pid() const noexcept override;
    virtual void execute(const CmdLine& cmd) override;
    virtual void terminate(const bool force) override;

  private:
    mutable std::mutex  proc_lock;

    SubProcessObserver* const observer {nullptr};

    static std::atomic<uint64_t>    instance_id;

    HANDLE events_pipe      {INVALID_HANDLE_VALUE};
    HANDLE errors_pipe      {INVALID_HANDLE_VALUE};
    HANDLE events_writer    {INVALID_HANDLE_VALUE};
    HANDLE errors_writer    {INVALID_HANDLE_VALUE};
    HANDLE proc_handle      {INVALID_HANDLE_VALUE};
    HANDLE io_port          {INVALID_HANDLE_VALUE};

    DWORD proc_id           {0};
    bool  enable_spawn      {true};

    ULONG_PTR events_key    {1};
    ULONG_PTR errors_key    {2};
    // Posted to the completion port by terminate()
    ULONG_PTR wakeup_key    {3};

    size_t  out_buffer_cap_idx  = 0;
    size_t  err_buffer_cap_idx  = 0;

    HANDLE create_pipe(const std::string& pipe_name);
    HANDLE create_pipe_writer(const std::string& pipe_name);
    HANDLE spawn_process(const CmdLine& cmd, HANDLE events_writer, HANDLE errors_writer);
    void read_subproc_output();
    void submit_read_op(
        HANDLE*         op_handle_ptr,
        OVERLAPPED*     op_io_state,
        char* const     op_read_buffer
    );
    void read_completion_handler(
        HANDLE*         op_handle_ptr,
        char*           op_read_buffer,
        OVERLAPPED*     op_io_state,
        std::string*    op_data,
        size_t&         dst_buffer_cap_idx,
        DWORD           bytes_read,
        const size_t    max_length,
        const bool      resubmit_read
    );
    void await_subproc_exit();

    void append_escaped(const std::string& src_text, std::string& dst_text);
    std::unique_ptr<char[]> copy_to_buffer(const std::string& text);

    void safe_close_handle(HANDLE* const handle_ptr) noexcept;
};

#endif /* SUBPROCESSNT_H */
