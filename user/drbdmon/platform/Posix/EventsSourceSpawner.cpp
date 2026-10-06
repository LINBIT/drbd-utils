#include <platform/Posix/EventsSourceSpawner.h>
#include <memory>
#include <cstring>
#include <thread>
#include <platform/Posix/posix_utils.h>

extern "C"
{
    #include <unistd.h>
    #include <signal.h>
    #include <spawn.h>
    #include <fcntl.h>
    #include <sys/wait.h>
    #include <errno.h>
}

extern char** environ;

const char* const EventsSourceSpawner::EVENTS_PROGRAM = "drbdsetup";
const char* const EventsSourceSpawner::EVENTS_PROGRAM_ARGS[] =
{
    "drbdsetup",
    "events2",
    "all",
    nullptr
};
const char* const EventsSourceSpawner::SAVED_EVENTS_PROGRAM = "drbd-events-log-supplier";

const unsigned int                  EventsSourceSpawner::WAITPID_REPEAT     = 5;
const std::chrono::milliseconds     EventsSourceSpawner::WAITPID_WAIT(375);

EventsSourceSpawner::EventsSourceSpawner(MessageLog& logRef):
    log(logRef)
{
}

EventsSourceSpawner::~EventsSourceSpawner()
{
    try
    {
        cleanup_child_processes_impl();
    }
    catch (EventsSourceException&)
    {
        // Triggered by cleanup_child_processes_impl() if the events source
        // process tracked by this instance exited
    }

    // Attempt to cleanup the zombie child process
    if (spawned_pid >= 0)
    {
        terminate_child_process();

        unsigned int repeat = 0;
        pid_t child_pid {0};
        int local_exit_status = -1;
        do
        {
            if (repeat > 0)
            {
                std::this_thread::sleep_for(WAITPID_WAIT);
            }
            child_pid = waitpid(spawned_pid, &local_exit_status, WNOHANG);
            ++repeat;
        }
        while (
            (child_pid > 0 && WIFEXITED(local_exit_status) == 0 && WIFSIGNALED(local_exit_status) == 0) ||
            (child_pid == 0 && repeat < WAITPID_REPEAT)
        );
    }

    restore_stdin_nonblocking();
}

pid_t EventsSourceSpawner::get_process_id()
{
    return spawned_pid;
}

int EventsSourceSpawner::get_events_out_fd()
{
    return out_pipe_fd[posix::PIPE_READ_SIDE];
}

int EventsSourceSpawner::get_events_err_fd()
{
    return err_pipe_fd[posix::PIPE_READ_SIDE];
}

// @throws std::bad_alloc, EventSourceException
void EventsSourceSpawner::spawn_source(const std::string* const save_file_path_ptr)
{
    // Initialize the pipes
    posix::Pipe out_pipe_mgr(&out_pipe_fd);
    posix::Pipe err_pipe_mgr(&err_pipe_fd);

    // Move the pipes' filedescriptors out of the range of the standard I/O
    // filedescriptors and make them close-on-exec, so they do not leak into
    // the events source process or into other concurrently spawned processes
    prepare_pipe_fd(out_pipe_fd[posix::PIPE_READ_SIDE]);
    prepare_pipe_fd(out_pipe_fd[posix::PIPE_WRITE_SIDE]);
    prepare_pipe_fd(err_pipe_fd[posix::PIPE_READ_SIDE]);
    prepare_pipe_fd(err_pipe_fd[posix::PIPE_WRITE_SIDE]);

    // Make the pipes' read end nonblocking
    set_nonblocking(out_pipe_fd[posix::PIPE_READ_SIDE]);
    set_nonblocking(err_pipe_fd[posix::PIPE_READ_SIDE]);

    // Make stdin nonblocking
    set_stdin_nonblocking();

    // Initialize the datastructures for posix_spawn())
    posix::SpawnFileActions pipe_init;
    posix::SpawnAttr spawn_attr;
    std::unique_ptr<posix::SpawnArgs> spawn_args;

    const char* provider_pgm = nullptr;
    if (save_file_path_ptr == nullptr || save_file_path_ptr->empty())
    {
        provider_pgm = EVENTS_PROGRAM;
        spawn_args = std::unique_ptr<posix::SpawnArgs>(new posix::SpawnArgs(EVENTS_PROGRAM_ARGS));
    }
    else
    {
        provider_pgm = SAVED_EVENTS_PROGRAM;
        const char* args[3];
        args[0] = SAVED_EVENTS_PROGRAM;
        args[1] = save_file_path_ptr->c_str();
        args[2] = nullptr;
        spawn_args = std::unique_ptr<posix::SpawnArgs>(new posix::SpawnArgs(args));
    }

    // Redirect stdout and stderr to the pipes write side
    // dup2() clears FD_CLOEXEC on the target filedescriptor, the pipes' original
    // filedescriptors are closed by FD_CLOEXEC when the program is executed
    checked_int_rc(
        posix_spawn_file_actions_adddup2(
            pipe_init.actions,
            out_pipe_fd[posix::PIPE_WRITE_SIDE],
            STDOUT_FILENO
        )
    );
    checked_int_rc(
        posix_spawn_file_actions_adddup2(
            pipe_init.actions,
            err_pipe_fd[posix::PIPE_WRITE_SIDE],
            STDERR_FILENO
        )
    );
    // Do not share the terminal with the events source program
    checked_int_rc(
        posix_spawn_file_actions_addopen(
            pipe_init.actions,
            STDIN_FILENO,
            "/dev/null",
            O_RDONLY,
            0
        )
    );

    // Reset ignored signals to the default action
    sigset_t mask;
    checked_int_rc(sigemptyset(&mask));
    checked_int_rc(sigaddset(&mask, SIGTERM));
    checked_int_rc(sigaddset(&mask, SIGHUP));
    checked_int_rc(sigaddset(&mask, SIGINT));
    checked_int_rc(sigaddset(&mask, SIGWINCH));
    checked_int_rc(sigaddset(&mask, SIGCHLD));
    checked_int_rc(posix_spawnattr_setsigdefault(spawn_attr.attr, &mask));

    // Unblock all signals, the signal mask is otherwise inherited from the current thread
    sigset_t unblock_mask;
    checked_int_rc(sigemptyset(&unblock_mask));
    checked_int_rc(posix_spawnattr_setsigmask(spawn_attr.attr, &unblock_mask));

    checked_int_rc(
        posix_spawnattr_setflags(
            spawn_attr.attr,
            static_cast<short> (POSIX_SPAWN_SETSIGDEF | POSIX_SPAWN_SETSIGMASK)
        )
    );

    // Attempt to spawn the events source program
    int spawn_rc = posix_spawnp(&spawned_pid, provider_pgm, pipe_init.actions, spawn_attr.attr,
                                spawn_args->args, environ);
    if (spawn_rc != 0)
    {
        spawned_pid = -1;
        log.add_entry(
            MessageLog::log_level::ALERT,
            "Spawning the events source process failed"
        );
        throw EventsSourceException();
    }

    // Close the local write side of the pipes
    out_pipe_mgr.close_write_side();
    err_pipe_mgr.close_write_side();

    // Keep the pipes open when leaving scope
    out_pipe_mgr.release();
    err_pipe_mgr.release();
}

// @throws EventsSourceException
void EventsSourceSpawner::cleanup_child_processes()
{
    cleanup_child_processes_impl();
}

// @throws EventsSourceException
void EventsSourceSpawner::cleanup_child_processes_impl()
{
    // Cleanup any child processes that have exited (zombie processes))
    pid_t child_pid {0};
    if (spawned_pid >= 0)
    {
        do
        {
            int exit_status = 0;
            child_pid = waitpid(spawned_pid, &exit_status, WNOHANG);
            if (spawned_pid != -1 && child_pid == spawned_pid &&
                (WIFEXITED(exit_status) || WIFSIGNALED(exit_status)))
            {
                // Events source process exited, throw an EventsSourceException
                // to trigger reinitialization of the application and
                // thereby a respawn of the events source process
                spawned_pid = -1;
                throw EventsSourceException();
            }
        }
        while (child_pid > 0);
    }
}

void EventsSourceSpawner::terminate_child_process() noexcept
{
    // Unless the child process exited already or was not ever spawned,
    // tell the child process to terminate
    if (spawned_pid != -1)
    {
        static_cast<void> (kill(spawned_pid, SIGTERM));
    }
}

// Moves the filedescriptor out of the range of the standard I/O filedescriptors
// if necessary, and sets FD_CLOEXEC on the filedescriptor
// @throws EventsSourceException
void EventsSourceSpawner::prepare_pipe_fd(int& fd)
{
    if (fd <= STDERR_FILENO)
    {
        const int moved_fd = fcntl(fd, F_DUPFD, STDERR_FILENO + 1);
        if (moved_fd == -1)
        {
            throw EventsSourceException();
        }
        posix::close_fd(fd);
        fd = moved_fd;
    }

    const int fd_flags = fcntl(fd, F_GETFD);
    if (fd_flags == -1 || fcntl(fd, F_SETFD, fd_flags | FD_CLOEXEC) == -1)
    {
        throw EventsSourceException();
    }
}

// Sets O_NONBLOCK on the specified filedescriptor
// @throws EventsSourceException
void EventsSourceSpawner::set_nonblocking(int fd)
{
    const int io_flags = fcntl(fd, F_GETFL, 0);
    if (io_flags == -1 || fcntl(fd, F_SETFL, io_flags | O_NONBLOCK) == -1)
    {
        throw EventsSourceException();
    }
}

// Sets O_NONBLOCK on stdin and saves the original flags for restore_stdin_nonblocking()
void EventsSourceSpawner::set_stdin_nonblocking() noexcept
{
    const int io_flags = fcntl(STDIN_FILENO, F_GETFL, 0);
    if (io_flags != -1)
    {
        if (!stdin_flags_saved)
        {
            stdin_orig_flags = io_flags;
            stdin_flags_saved = true;
        }
        if ((io_flags & O_NONBLOCK) == 0)
        {
            static_cast<void> (fcntl(STDIN_FILENO, F_SETFL, io_flags | O_NONBLOCK));
        }
    }
}

// Restores the original state of O_NONBLOCK on stdin
void EventsSourceSpawner::restore_stdin_nonblocking() noexcept
{
    if (stdin_flags_saved)
    {
        const int io_flags = fcntl(STDIN_FILENO, F_GETFL, 0);
        if (io_flags != -1)
        {
            const int restored_flags = (io_flags & ~O_NONBLOCK) | (stdin_orig_flags & O_NONBLOCK);
            if (restored_flags != io_flags)
            {
                static_cast<void> (fcntl(STDIN_FILENO, F_SETFL, restored_flags));
            }
        }
        stdin_flags_saved = false;
    }
}

// Throws EventsSourceException if rc is not equal to 0
// @throws EventsSourceException
void EventsSourceSpawner::checked_int_rc(int rc) const
{
    if (rc != 0)
    {
        throw EventsSourceException();
    }
}
