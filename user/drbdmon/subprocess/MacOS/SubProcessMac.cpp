#include <string>
#include <cstring>
#include <algorithm>
#include <stdexcept>
#include <system_error>
#include <subprocess/MacOS/SubProcessMac.h>

extern "C"
{
    #include <unistd.h>
    #include <spawn.h>
    #include <signal.h>
    #include <fcntl.h>
    #include <sys/types.h>
    #include <sys/event.h>
    #include <sys/time.h>
    #include <sys/wait.h>
    #include <errno.h>
}

extern char** environ;

const int       SubProcessMac::FIRED_EVENTS_COUNT       = 3;

// Buffer capacity increment steps. Increment steps must be larger than the buffer size for efficient operation.
// 16 kiB, 64 kiB
const size_t    SubProcessMac::BUFFER_CAP[]             = {1UL << 14, 1UL << 16};
const size_t    SubProcessMac::BUFFER_CAP_SIZE          = sizeof (SubProcessMac::BUFFER_CAP) / sizeof (size_t);

std::unique_ptr<const char*[]>  SubProcessMac::env_base_ptr;
size_t                          SubProcessMac::env_base_ptr_count   {0};
std::unique_ptr<char[]>         SubProcessMac::env_base;
size_t                          SubProcessMac::env_base_size        {0};
Once                            SubProcessMac::env_init;

const std::function<void()>     SubProcessMac::env_init_func = &SubProcessMac::env_init_impl;


SubProcessMac::SubProcessMac(SubProcessObserver* const observer_ref):
    SubProcess::SubProcess(),
    observer(observer_ref)
{
    subproc_stdout_pipe[PIPE_READ]  = -1;
    subproc_stdout_pipe[PIPE_WRITE] = -1;
    subproc_stderr_pipe[PIPE_READ]  = -1;
    subproc_stderr_pipe[PIPE_WRITE] = -1;
    wakeup_pipe[PIPE_READ]          = -1;
    wakeup_pipe[PIPE_WRITE]         = -1;
}

SubProcessMac::~SubProcessMac() noexcept
{
    close_fd(poll_fd);
    close_fd(subproc_stdout_pipe[PIPE_READ]);
    close_fd(subproc_stdout_pipe[PIPE_WRITE]);
    close_fd(subproc_stderr_pipe[PIPE_READ]);
    close_fd(subproc_stderr_pipe[PIPE_WRITE]);
    close_fd(wakeup_pipe[PIPE_READ]);
    close_fd(wakeup_pipe[PIPE_WRITE]);
}

uint64_t SubProcessMac::get_pid() const noexcept
{
    proc_lock.lock();
    const uint64_t generic_pid = subproc_id > 0 ? static_cast<uint64_t> (subproc_id) : 0;
    proc_lock.unlock();
    return generic_pid;
}

// @throws SubProcess::Exception
void SubProcessMac::execute(const CmdLine& cmd)
{
    std::unique_ptr<SubProcessMac::SysExecArgs> sys_cmd_line(new SubProcessMac::SysExecArgs(cmd));

    // Set up a custom environment with additional entries
    std::unique_ptr<const char*[]> env_custom_ptr;
    const size_t env_additional_entry_count = cmd.get_environment_entry_count();
    if (env_additional_entry_count >= 1)
    {
        // Static initialization of the base environment for all threads
        // FIXME: Handle exceptions
        env_init.executeOnce(env_init_func);

        const size_t env_custom_ptr_count = env_base_ptr_count + env_additional_entry_count;
        env_custom_ptr = std::unique_ptr<const char*[]> (new const char*[env_custom_ptr_count + 1]);
        for (size_t env_idx = 0; env_idx < env_base_ptr_count; ++env_idx)
        {
            env_custom_ptr[env_idx] = env_base_ptr[env_idx];
        }
        CmdLine::StringList::ValuesIterator env_additional_iter(cmd.get_environment_entry_iterator());
        for (size_t env_idx = env_base_ptr_count;
            env_idx < env_custom_ptr_count && env_additional_iter.has_next();
            ++env_idx)
        {
            std::string* const env_string = env_additional_iter.next();
            const char* const env_data = env_string->c_str();
            env_custom_ptr[env_idx] = env_data;
        }
        env_custom_ptr[env_custom_ptr_count] = nullptr;
    }

    std::unique_ptr<posix_spawn_file_actions_t> file_actions_mgr(new posix_spawn_file_actions_t);
    std::unique_ptr<posix_spawnattr_t> spawn_attr_mgr(new posix_spawnattr_t);

    posix_spawn_file_actions_t* const file_actions = file_actions_mgr.get();
    posix_spawnattr_t* const spawn_attr = spawn_attr_mgr.get();

    std::exception_ptr stored_exc;

    bool have_file_actions = false;
    bool have_spawn_attr = false;
    bool spawned = false;
    try
    {
        // macOS does not support pipe2(), therefore the pipes are created without O_CLOEXEC
        // and FD_CLOEXEC is set separately
        throw_if_nonzero(
            pipe(subproc_stdout_pipe),
            "Creation of the stdout pipe failed"
        );

        throw_if_nonzero(
            pipe(subproc_stderr_pipe),
            "Creation of the stderr pipe failed"
        );

        throw_if_nonzero(
            pipe(wakeup_pipe),
            "Creation of the wakeup pipe failed"
        );

        // All pipe file descriptors are close-on-exec, so that they do not leak into processes that are
        // spawned concurrently by other threads. The posix_spawn() dup2 actions clear FD_CLOEXEC on the
        // subprocess' stdout and stderr file descriptors.
        set_fd_flags(subproc_stdout_pipe[PIPE_READ], true, "Configuring the stdout pipe read end failed");
        set_fd_flags(subproc_stdout_pipe[PIPE_WRITE], false, "Configuring the stdout pipe write end failed");
        set_fd_flags(subproc_stderr_pipe[PIPE_READ], true, "Configuring the stderr pipe read end failed");
        set_fd_flags(subproc_stderr_pipe[PIPE_WRITE], false, "Configuring the stderr pipe write end failed");
        set_fd_flags(wakeup_pipe[PIPE_READ], true, "Configuring the wakeup pipe read end failed");
        set_fd_flags(wakeup_pipe[PIPE_WRITE], true, "Configuring the wakeup pipe write end failed");

        throw_if_nonzero(
            posix_spawn_file_actions_init(file_actions),
            "Initialization of the file_actions data structure failed"
        );
        have_file_actions = true;

        throw_if_nonzero(
            posix_spawnattr_init(spawn_attr),
            "Initialization of the spawn_attr data structure failed"
        );
        have_spawn_attr = true;

        throw_if_nonzero(
            posix_spawn_file_actions_adddup2(
                file_actions,
                subproc_stdout_pipe[PIPE_WRITE],
                STDOUT_FILENO
            ),
            "Connecting the stdout pipe failed"
        );
        throw_if_nonzero(
            posix_spawn_file_actions_adddup2(
                file_actions,
                subproc_stderr_pipe[PIPE_WRITE],
                STDERR_FILENO
            ),
            "Connecting the stderr pipe failed"
        );
        // The subprocess shares stdin with this process.
        // Due to POSIX_SPAWN_CLOEXEC_DEFAULT, it would be closed otherwise.
        throw_if_nonzero(
            posix_spawn_file_actions_addinherit_np(
                file_actions,
                STDIN_FILENO
            ),
            "Connecting stdin failed"
        );

        // Reset ignored signals to the default action
        sigset_t default_mask;
        throw_if_nonzero(sigemptyset(&default_mask), "Initialization of the signal default mask failed");
        throw_if_nonzero(sigaddset(&default_mask, SIGTERM), "Initialization of the signal default mask failed");
        throw_if_nonzero(sigaddset(&default_mask, SIGHUP), "Initialization of the signal default mask failed");
        throw_if_nonzero(sigaddset(&default_mask, SIGINT), "Initialization of the signal default mask failed");
        throw_if_nonzero(sigaddset(&default_mask, SIGWINCH), "Initialization of the signal default mask failed");
        throw_if_nonzero(sigaddset(&default_mask, SIGCHLD), "Initialization of the signal default mask failed");
        throw_if_nonzero(
            posix_spawnattr_setsigdefault(spawn_attr, &default_mask),
            "Setting the signal default mask failed"
        );

        // Unblock all signals, the signal mask is otherwise inherited from the current thread,
        // which blocks all signals
        sigset_t unblock_mask;
        throw_if_nonzero(sigemptyset(&unblock_mask), "Initialization of the signal mask failed");
        throw_if_nonzero(
            posix_spawnattr_setsigmask(spawn_attr, &unblock_mask),
            "Setting the signal mask failed"
        );

        // POSIX_SPAWN_CLOEXEC_DEFAULT (Apple extension) closes all file descriptors in the subprocess,
        // except for those that are set up by the file actions
        throw_if_nonzero(
            posix_spawnattr_setflags(
                spawn_attr,
                static_cast<short> (POSIX_SPAWN_SETSIGDEF | POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_CLOEXEC_DEFAULT)
            ),
            "Setting the spawn_attr flags failed"
        );

        char** exec_args = sys_cmd_line->get_exec_args();
        int spawn_rc = 0;

        // POSIX states that the environment is in fact effectively const in posix_spawn, and it's only passed
        // as char** rather than const char** for historic reasons
        char** proc_environ = env_custom_ptr == nullptr ? environ : const_cast<char**> (env_custom_ptr.get());

        proc_lock.lock();
        // enable_spawn is false if terminate() was called before the external program was started
        const bool spawn_enabled = enable_spawn;
        if (spawn_enabled)
        {
            spawn_rc = posix_spawn(&subproc_id, exec_args[0], file_actions, spawn_attr, exec_args, proc_environ);
            spawned = spawn_rc == 0;
            if (!spawned)
            {
                // The process ID is unspecified if posix_spawn() fails, and must not be used by terminate()
                subproc_id = -1;
            }
        }
        proc_lock.unlock();

        if (spawned)
        {
            close_fd(subproc_stdout_pipe[PIPE_WRITE]);
            close_fd(subproc_stderr_pipe[PIPE_WRITE]);

            if (observer != nullptr)
            {
                observer->notify_queue_changed();
            }

            read_subproc_output();
        }
        else
        if (spawn_enabled)
        {
            std::string error_msg("Execution of the external program failed: ");
            if (exec_args[0] != nullptr)
            {
                error_msg += exec_args[0];
                error_msg += ": ";
            }
            error_msg += std::generic_category().message(spawn_rc);
            throw SubProcess::Exception(error_msg);
        }
        else
        {
            exit_status.store(EXIT_STATUS_FAILED);
            set_error_message(TERMINATED_BEFORE_START_MSG);
        }
    }
    catch (std::exception& exc)
    {
        stored_exc = std::current_exception();
    }

    // Close the pipes on all paths, not only when the object is destroyed, because a task entry can remain
    // in the queue of finished tasks for a long time.
    // If reading the subprocess' output failed, the subprocess may still be running. Closing the read ends
    // of the pipes before waiting for the subprocess to exit ensures that it can not block indefinitely
    // on a full pipe.
    close_fd(poll_fd);
    close_fd(subproc_stdout_pipe[PIPE_READ]);
    close_fd(subproc_stdout_pipe[PIPE_WRITE]);
    close_fd(subproc_stderr_pipe[PIPE_READ]);
    close_fd(subproc_stderr_pipe[PIPE_WRITE]);

    if (spawned)
    {
        await_subproc_exit();
    }

    // terminate() uses the wakeup pipe from another thread
    proc_lock.lock();
    close_fd(wakeup_pipe[PIPE_READ]);
    close_fd(wakeup_pipe[PIPE_WRITE]);
    proc_lock.unlock();

    if (have_file_actions)
    {
        posix_spawn_file_actions_destroy(file_actions);
    }
    if (have_spawn_attr)
    {
        posix_spawnattr_destroy(spawn_attr);
    }

    if (stored_exc != nullptr)
    {
        std::rethrow_exception(stored_exc);
    }
}

void SubProcessMac::terminate(const bool force)
{
    // execute() closes the wakeup pipe while holding proc_lock, therefore, its file descriptor
    // remains valid while it is used here.
    // The thread that executes the external process stores the exit status after the process has been reaped,
    // therefore, the exit status check still races with that thread.
    proc_lock.lock();
    enable_spawn = false;
    if (subproc_id != -1 && exit_status.load() == SubProcess::EXIT_STATUS_NONE)
    {
        kill(subproc_id, (force ? SIGKILL : SIGTERM));
        if (wakeup_pipe[PIPE_WRITE] != -1)
        {
            const char wakeup_char = 0;
            ssize_t write_count = 0;
            do
            {
                errno = 0;
                write_count = write(wakeup_pipe[PIPE_WRITE], &wakeup_char, 1);
            }
            while (write_count == -1 && errno == EINTR);
        }
    }
    proc_lock.unlock();
}

void SubProcessMac::await_subproc_exit() noexcept
{
    int local_exit_status = -1;
    int wait_result = -1;
    do
    {
        errno = 0;
        wait_result = waitpid(subproc_id, &local_exit_status, 0);
        if (wait_result > 0)
        {
            if (WIFEXITED(local_exit_status) != 0)
            {
                exit_status.store(WEXITSTATUS(local_exit_status));
            }
            else
            if (WIFSIGNALED(local_exit_status) != 0)
            {
                // Terminated by a signal, reported as 128 + signal number, like shells do
                exit_status.store(128 + WTERMSIG(local_exit_status));
            }
        }
    }
    while ((wait_result == -1 && errno == EINTR) ||
           (wait_result >= 0 && WIFEXITED(local_exit_status) == 0 && WIFSIGNALED(local_exit_status) == 0));
    if (wait_result <= 0)
    {
        exit_status.store(EXIT_STATUS_FAILED);
    }
}

// @throws std::bad_alloc
void SubProcessMac::read_subproc_output()
{
    std::unique_ptr<char[]> read_buffer(new char[READ_BUFFER_SIZE]);

    std::unique_ptr<struct kevent[]>    fired_events(new struct kevent[FIRED_EVENTS_COUNT]);

    struct kevent* const fired_events_ptr = fired_events.get();

    char* const     read_buffer_ptr     = read_buffer.get();

    poll_fd = kqueue();
    if (poll_fd == -1)
    {
        throw SubProcessMac::Exception("I/O channel polling initialization failed");
    }

    try
    {
        register_fd(subproc_stdout_pipe[PIPE_READ], "I/O event setup for the stdout pipe failed");
        register_fd(subproc_stderr_pipe[PIPE_READ], "I/O event setup for the stderr pipe failed");
        register_fd(wakeup_pipe[PIPE_READ], "I/O event setup for the wakeup pipe failed");
    }
    catch (SubProcessMac::Exception&)
    {
        close_fd(poll_fd);
        throw;
    }

    bool poll_fds = false;
    int event_count = 0;
    int kevent_errno = 0;
    do
    {
        const bool have_stdout = subproc_stdout_pipe[PIPE_READ] != -1;
        const bool have_stderr = subproc_stderr_pipe[PIPE_READ] != -1;
        poll_fds = have_stdout || have_stderr;

        kevent_errno = 0;
        if (poll_fds)
        {
            errno = 0;
            event_count = kevent(poll_fd, nullptr, 0, fired_events_ptr, FIRED_EVENTS_COUNT, nullptr);
            kevent_errno = errno;
            if (event_count > -1)
            {
                for (size_t idx = 0; idx < static_cast<size_t> (event_count); ++idx)
                {
                    // The read filter remains active while data is available, and reports the end of the
                    // stream once all data has been read. read_subproc_fd() closes the file descriptor when it
                    // reaches the end of the stream, which also removes it from the kqueue.
                    const int fired_fd = static_cast<int> (fired_events_ptr[idx].ident);
                    if (fired_fd == subproc_stdout_pipe[PIPE_READ])
                    {
                        read_subproc_fd(subproc_stdout_pipe[PIPE_READ], read_buffer_ptr,
                                        subproc_out, out_buffer_cap_idx, SUBPROC_OUT_MAX_SIZE);
                    }
                    else
                    if (fired_fd == subproc_stderr_pipe[PIPE_READ])
                    {
                        read_subproc_fd(subproc_stderr_pipe[PIPE_READ], read_buffer_ptr,
                                        subproc_err, err_buffer_cap_idx, SUBPROC_ERR_MAX_SIZE);
                    }
                    else
                    if (fired_fd == wakeup_pipe[PIPE_READ])
                    {
                        ssize_t read_count = 0;
                        do
                        {
                            errno = 0;
                            read_count = read(wakeup_pipe[PIPE_READ], read_buffer_ptr, READ_BUFFER_SIZE);
                        }
                        while (read_count >= 1 || (read_count == -1 && errno == EINTR));

                        poll_fds = false;
                    }
                }
            }
        }
    }
    while (poll_fds && (event_count != -1 || kevent_errno == EINTR));

    close_fd(poll_fd);
}

// @throws std::bad_alloc
void SubProcessMac::read_subproc_fd(
    int&            subproc_fd,
    char* const     read_buffer_ptr,
    std::string&    dst_buffer,
    size_t&         dst_buffer_cap_idx,
    const size_t    max_size
)
{
    errno = 0;
    const ssize_t read_count = read(subproc_fd, read_buffer_ptr, READ_BUFFER_SIZE);
    if (read_count >= 1)
    {
        const size_t current_length = dst_buffer.length();
        if (current_length < max_size)
        {
            const size_t copy_length = std::min(
                static_cast<ssize_t> (max_size - current_length), read_count
            );
            const size_t result_length = current_length + copy_length;
            if (result_length > dst_buffer.capacity())
            {
                if (dst_buffer_cap_idx < BUFFER_CAP_SIZE)
                {
                    dst_buffer.reserve(std::min(BUFFER_CAP[dst_buffer_cap_idx], max_size));
                    ++dst_buffer_cap_idx;
                }
                else
                {
                    dst_buffer.reserve(max_size);
                }
            }
            dst_buffer.append(read_buffer_ptr, copy_length);
        }
    }
    else
    if (read_count == 0 || (errno != EINTR && errno != EAGAIN))
    {
        // End of stream or I/O error, closing the file descriptor also removes it from the kqueue
        close_fd(subproc_fd);
    }
}

// @throws SubProcess::Exception
void SubProcessMac::register_fd(const int fd, const char* const error_msg)
{
    struct kevent event_ctl;
    EV_SET(&event_ctl, fd, EVFILT_READ, EV_ADD, 0, 0, nullptr);
    throw_if_nonzero(kevent(poll_fd, &event_ctl, 1, nullptr, 0, nullptr), error_msg);
}

// Sets FD_CLOEXEC, and optionally O_NONBLOCK, on the specified file descriptor
// @throws SubProcess::Exception
void SubProcessMac::set_fd_flags(const int fd, const bool nonblocking, const char* const error_msg)
{
    const int fd_flags = fcntl(fd, F_GETFD);
    if (fd_flags == -1 || fcntl(fd, F_SETFD, fd_flags | FD_CLOEXEC) == -1)
    {
        throw SubProcessMac::Exception(error_msg);
    }
    if (nonblocking)
    {
        const int io_flags = fcntl(fd, F_GETFL, 0);
        if (io_flags == -1 || fcntl(fd, F_SETFL, io_flags | O_NONBLOCK) == -1)
        {
            throw SubProcessMac::Exception(error_msg);
        }
    }
}

// @throws SubProcess::Exception
void SubProcessMac::throw_if_nonzero(const int rc, const char* const error_msg)
{
    if (rc != 0)
    {
        throw SubProcessMac::Exception(error_msg);
    }
}

void SubProcessMac::close_fd(int& fd) noexcept
{
    if (fd != -1)
    {
        int rc = 0;
        do
        {
            errno = 0;
            rc = close(fd);
        }
        while (rc != 0 && errno == EINTR);
        fd = -1;
    }
}

SubProcessMac::SysExecArgs::SysExecArgs(const CmdLine& cmd):
    arg_count(cmd.get_argument_count())
{
    try
    {
        arg_array_mgr = std::unique_ptr<char*[]>(new char*[arg_count + 1]);
        char** arg_array = arg_array_mgr.get();
        for (size_t arg_idx = 0; arg_idx <= arg_count; ++arg_idx)
        {
            arg_array[arg_idx] = nullptr;
        }

        CmdLine::StringList::ValuesIterator arg_iter(cmd.get_argument_iterator());
        for (size_t arg_idx = 0; arg_iter.has_next() && arg_idx < arg_count; ++arg_idx)
        {
            const std::string* const cur_arg = arg_iter.next();
            if (cur_arg != nullptr)
            {
                const size_t cur_arg_length = cur_arg->length();
                arg_array[arg_idx] = new char[cur_arg_length + 1];
                std::memcpy(arg_array[arg_idx], cur_arg->c_str(), cur_arg_length);
                arg_array[arg_idx][cur_arg_length] = '\0';
            }
        }
    }
    catch (std::bad_alloc&)
    {
        cleanup();
        throw;
    }
}

SubProcessMac::SysExecArgs::~SysExecArgs() noexcept
{
    cleanup();
}

char** SubProcessMac::SysExecArgs::get_exec_args() noexcept
{
    return arg_array_mgr.get();
}

void SubProcessMac::SysExecArgs::cleanup() noexcept
{
    if (arg_array_mgr != nullptr)
    {
        for (size_t arg_idx = 0; arg_idx < arg_count; ++arg_idx)
        {
            char* cur_arg = arg_array_mgr[arg_idx];
            if (cur_arg != nullptr)
            {
                delete[] cur_arg;
                arg_array_mgr[arg_idx] = nullptr;
            }
        }
    }
}

// FIXME: Max range, numbers of entries in the environment?
// FIXME: Max size of the environment?
void SubProcessMac::env_init_impl()
{
    try
    {
        env_base_ptr_count = 0;
        env_base_size = 0;

        if (environ != nullptr)
        {
            // Count environment entries and measure size of the environment data
            {
                size_t env_idx = 0;
                while (environ[env_idx] != nullptr)
                {
                    ++env_base_ptr_count;
                    const char* const entry = environ[env_idx];
                    const size_t entry_size = std::strlen(entry);
                    env_base_size += entry_size;
                    // Trailing null byte
                    ++env_base_size;
                    ++env_idx;
                }
            }

            // Create a copy of the environment data
            {
                std::string contents;
                contents.reserve(env_base_size);
                for (size_t env_idx = 0; env_idx < env_base_ptr_count; ++env_idx)
                {
                    if (env_idx > 0)
                    {
                        contents += '\0';
                    }
                    const char* const entry = environ[env_idx];
                    contents += entry;
                }
                env_base_size = contents.length() + 1; // Includes trailing null byte
                env_base = std::unique_ptr<char[]> (new char[env_base_size]);
                {
                    const char* const contents_data = contents.c_str();
                    std::memcpy(
                        static_cast<void*> (env_base.get()),
                        static_cast<const void*> (contents_data),
                        env_base_size
                    );
                }
            }

            // Create the list of pointers with a pointer to each environment entry
            env_base_ptr = std::unique_ptr<const char*[]> (new const char*[env_base_ptr_count + 1]);
            {
                const char* const ptr_to_env_base = env_base.get();
                size_t offset = 0;
                for (size_t env_idx = 0; env_idx < env_base_ptr_count && offset < env_base_size; ++env_idx)
                {
                    const char* const entry_ptr = &ptr_to_env_base[offset];
                    env_base_ptr[env_idx] = entry_ptr;

                    while (offset < env_base_size && ptr_to_env_base[offset] != '\0')
                    {
                        ++offset;
                    }
                    if (offset < env_base_size)
                    {
                        ++offset;
                    }
                }
            }
            env_base_ptr[env_base_ptr_count] = nullptr;
        }

        if (env_base_ptr == nullptr)
        {
            env_base_ptr = std::unique_ptr<const char*[]> (new const char*[1]);
            env_base_ptr[0] = nullptr;
        }
    }
    catch (std::exception&)
    {
        env_base_ptr = nullptr;
        env_base = nullptr;

        env_base_ptr_count = 0;
        env_base_size = 0;

        throw;
    }
}
