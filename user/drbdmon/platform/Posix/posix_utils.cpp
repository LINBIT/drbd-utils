#include <platform/Posix/posix_utils.h>
#include <platform/time_utils.h>
#include <exceptions.h>
#include <cstring>
#include <cerrno>

extern "C"
{
    #include <unistd.h>
    #include <spawn.h>
    #include <time.h>
    #include <signal.h>
}

bool time_utils::to_utc_fields(const std::time_t time_value, std::tm& fields) noexcept
{
    return gmtime_r(&time_value, &fields) != nullptr;
}

namespace posix
{
    const size_t PIPE_READ_SIDE   = 0;
    const size_t PIPE_WRITE_SIDE  = 1;

    void close_fd(int& fd) noexcept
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

    void unblock_exit_signals() noexcept
    {
        sigset_t signal_mask;
        if (sigemptyset(&signal_mask) == 0)
        {
            // These calls are unchecked; if adding a signal fails,
            // it cannot be fixed anyway
            sigaddset(&signal_mask, SIGTERM);
            sigaddset(&signal_mask, SIGINT);
            sigaddset(&signal_mask, SIGHUP);
            pthread_sigmask(SIG_UNBLOCK, &signal_mask, nullptr);
        }
    }

    // @throws std::bad_alloc, EventsSourceException
    SpawnFileActions::SpawnFileActions()
    {
        actions_mgr = std::unique_ptr<posix_spawn_file_actions_t>(new posix_spawn_file_actions_t);
        actions = actions_mgr.get();
        const int rc = posix_spawn_file_actions_init(actions);
        if (rc != 0)
        {
            if (rc == ENOMEM)
            {
                throw std::bad_alloc();
            }
            throw EventsSourceException();
        }
    }

    SpawnFileActions::~SpawnFileActions() noexcept
    {
        posix_spawn_file_actions_destroy(actions);
        actions = nullptr;
    }

    // @throws std::bad_alloc, EventsSourceException
    SpawnAttr::SpawnAttr()
    {
        attr_mgr = std::unique_ptr<posix_spawnattr_t>(new posix_spawnattr_t);
        attr = attr_mgr.get();
        const int rc = posix_spawnattr_init(attr);
        if (rc != 0)
        {
            if (rc == ENOMEM)
            {
                throw std::bad_alloc();
            }
            throw EventsSourceException();
        }
    }

    SpawnAttr::~SpawnAttr() noexcept
    {
        posix_spawnattr_destroy(attr);
        attr = nullptr;
    }

    // @throws std::bad_alloc
    SpawnArgs::SpawnArgs(const char* const arg_list[])
    {
        while (arg_list[args_size] != nullptr)
        {
            ++args_size;
        }
        ++args_size;
        try
        {
            args = new char*[args_size];
            for (size_t idx = 0; idx < args_size - 1; ++idx)
            {
                // If the allocation fails, make sure there is a null pointer in this slot
                args[idx] = nullptr;
                size_t arg_length = std::strlen(arg_list[idx]) + 1;
                args[idx] = new char[arg_length];
                std::memcpy(args[idx], arg_list[idx], arg_length);
            }
            args[args_size - 1] = nullptr;
        }
        catch (std::bad_alloc&)
        {
            if (args != nullptr)
            {
                destroy();
            }
            throw;
        }
    }

    SpawnArgs::~SpawnArgs() noexcept
    {
        destroy();
    }

    void SpawnArgs::destroy() noexcept
    {
        for (size_t idx = 0; idx < args_size && args[idx] != nullptr; ++idx)
        {
            delete[] args[idx];
            args[idx] = nullptr;
        }
        delete[] args;
        args = nullptr;
    }

    // @throws EventsSourceException
    Pipe::Pipe(int (*pipe_fd)[2])
    {
        managed_pipe = pipe_fd;
        if (pipe(*pipe_fd) != 0)
        {
            throw EventsSourceException();
        }
    }

    Pipe::~Pipe() noexcept
    {
        if (managed_pipe != nullptr)
        {
            posix::close_fd((*managed_pipe)[PIPE_READ_SIDE]);
            posix::close_fd((*managed_pipe)[PIPE_WRITE_SIDE]);
        }
    }

    void Pipe::release() noexcept
    {
        managed_pipe = nullptr;
    }

    void Pipe::close_read_side() noexcept
    {
        if (managed_pipe != nullptr)
        {
            posix::close_fd((*managed_pipe)[PIPE_READ_SIDE]);
        }
    }

    void Pipe::close_write_side() noexcept
    {
        if (managed_pipe != nullptr)
        {
            posix::close_fd((*managed_pipe)[PIPE_WRITE_SIDE]);
        }
    }
}
