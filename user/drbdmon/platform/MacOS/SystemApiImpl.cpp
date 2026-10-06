#include <platform/MacOS/SystemApiImpl.h>
#include <subprocess/MacOS/SubProcessMac.h>
#include <platform/Posix/EventsSourceSpawner.h>
#include <platform/MacOS/EventsIo.h>
#include <platform/Posix/IntervalTimerImpl.h>
#include <platform/Posix/TermSizeImpl.h>
#include <platform/Posix/DisplayIoImpl.h>
#include <platform/Posix/TerminalControlImpl.h>
#include <platform/Posix/posix_utils.h>
#include <exceptions.h>
#include <cstring>

extern "C"
{
    #include <unistd.h>
    #include <signal.h>
    #include <sys/types.h>
    #include <sys/utsname.h>
    #include <sys/stat.h>
}

const char* const   MacOsApi::CONFIG_FILE_NAME  = ".drbdmon.ces";
const char* const   MacOsApi::ENV_KEY_HOME      = "HOME";

extern char** environ;

MacOsApi::MacOsApi()
{
    sigemptyset(&saved_mask);
}

MacOsApi::~MacOsApi() noexcept
{
}

// Threads inherit the signal mask of the thread that creates them. Blocking all signals while
// creating a thread ensures that signals are only handled by the thread that waits for events.
void MacOsApi::pre_thread_invocation()
{
    sigset_t thread_mask;
    sigfillset(&thread_mask);
    sigemptyset(&saved_mask);
    pthread_sigmask(SIG_BLOCK, &thread_mask, &saved_mask);
}

void MacOsApi::post_thread_invocation()
{
    pthread_sigmask(SIG_SETMASK, &saved_mask, nullptr);
}

void MacOsApi::allow_exit_signals()
{
    posix::unblock_exit_signals();
}

std::unique_ptr<CoreIo> MacOsApi::create_core_io(EventsSource& evt_source)
{
    return std::unique_ptr<CoreIo>(dynamic_cast<CoreIo*> (new EventsIo(evt_source)));
}

std::unique_ptr<EventsSource> MacOsApi::create_events_source(MessageLog& msg_log)
{
    return std::unique_ptr<EventsSource>(dynamic_cast<EventsSource*> (new EventsSourceSpawner(msg_log)));
}

std::unique_ptr<SubProcess> MacOsApi::create_subprocess_handler(SubProcessObserver* const observer_ref)
{
    return std::unique_ptr<SubProcess>(dynamic_cast<SubProcess*> (new SubProcessMac(observer_ref)));
}

std::unique_ptr<TerminalControl> MacOsApi::create_terminal_control()
{
    return std::unique_ptr<TerminalControl>(dynamic_cast<TerminalControl*> (new TerminalControlImpl()));
}

std::unique_ptr<IntervalTimer> MacOsApi::create_interval_timer(
    MessageLog&         msg_log,
    const std::uint16_t interval_msec
)
{
    return std::unique_ptr<IntervalTimer>(dynamic_cast<IntervalTimer*> (new IntervalTimerImpl(msg_log, interval_msec)));
}

std::unique_ptr<TermSize> MacOsApi::create_term_size_handler()
{
    return std::unique_ptr<TermSize>(dynamic_cast<TermSize*> (new TermSizeImpl()));
}

std::unique_ptr<DisplayIo> MacOsApi::create_display_io()
{
    return std::unique_ptr<DisplayIo>(dynamic_cast<DisplayIo*> (new DisplayIoImpl(STDOUT_FILENO)));
}

bool MacOsApi::is_file_accessible(const char* const file_path) const
{
    struct stat file_info;
    std::memset(&file_info, 0, sizeof (file_info));

    const int stat_rc = stat(file_path, &file_info);
    return stat_rc == 0;
}

std::string MacOsApi::get_config_file_path()
{
    std::string path;
    if (environ != nullptr)
    {
        const char* const home_dir = getenv(ENV_KEY_HOME);
        if (home_dir != nullptr)
        {
            path.append(home_dir);
            path.append("/");
            path.append(CONFIG_FILE_NAME);
        }
    }
    return path;
}

void MacOsApi::prepare_save_config_file()
{
    // No-op on macOS
}

std::string MacOsApi::file_name_for_path(const std::string path) const
{
    std::string file_name;
    const size_t split_idx = path.rfind('/');
    if (split_idx == std::string::npos)
    {
        file_name = path;
    }
    else
    {
        file_name = path.substr(split_idx + 1);
    }
    return file_name;
}

namespace system_api
{
    std::unique_ptr<SystemApi> create_system_api()
    {
        return std::unique_ptr<SystemApi>(dynamic_cast<SystemApi*> (new MacOsApi()));
    }

    bool init_security(MessageLog& log)
    {
        bool ids_safe = false;
        try
        {
            // macOS does not support getresuid()/getresgid() and setresuid()/setresgid(), therefore the
            // saved set-user-ID and saved set-group-ID cannot be queried or set directly.
            // This function runs immediately after the program was executed, and exec() sets the saved ids
            // to the effective ids, therefore, the saved ids are equal to the effective ids at this point.

            // Get the user ids of the current process
            uid_t real_user = getuid();
            uid_t eff_user = geteuid();

            // Get the group ids of the current process
            gid_t real_group = getgid();
            gid_t eff_group = getegid();

            // Unless already equal, set effective user id = real user id, or
            // if the real user id is root, then this program is probably setuid
            // to some non-root account and being executed by root in an attempt
            // to drop root privileges, therefore set the real user id to the
            // effective user id in this case.
            // The user id that is not retained is the one that is dropped.
            const bool adjust_user = eff_user != real_user;
            uid_t dropped_user = eff_user;
            if (adjust_user)
            {
                if (real_user == 0)
                {
                    dropped_user = real_user;
                    real_user = eff_user;
                }
                else
                {
                    dropped_user = eff_user;
                    eff_user = real_user;
                }
            }

            // Analogous to adjusting the user ids, adjust the group ids to
            // non-root if real group id and effective group id do not match
            const bool adjust_group = eff_group != real_group;
            gid_t dropped_group = eff_group;
            if (adjust_group)
            {
                if (real_group == 0)
                {
                    dropped_group = real_group;
                    real_group = eff_group;
                }
                else
                {
                    dropped_group = eff_group;
                    eff_group = real_group;
                }
            }

            // Setting the real and the effective id to the same value with setregid()/setreuid() also sets
            // the saved id to that value.
            // Group ids are adjusted before user ids, which is the conventional order for dropping privileges.
            if (adjust_group)
            {
                if (setregid(real_group, eff_group) != 0)
                {
                    throw SysException();
                }
            }
            if (adjust_user)
            {
                if (setreuid(real_user, eff_user) != 0)
                {
                    throw SysException();
                }
            }

            // Cross-check adjusted user & group ids
            if (getuid() != real_user || geteuid() != real_user ||
                getgid() != real_group || getegid() != real_group)
            {
                throw SysException();
            }

            // The saved ids cannot be queried. Unless the process runs as root, which can change its ids
            // arbitrarily anyway, cross-check that the dropped ids cannot be regained, which would only be
            // possible if the saved ids had not been adjusted.
            if (real_user != 0)
            {
                if (adjust_group && setegid(dropped_group) == 0)
                {
                    static_cast<void> (setegid(real_group));
                    throw SysException();
                }
                if (adjust_user && seteuid(dropped_user) == 0)
                {
                    static_cast<void> (seteuid(real_user));
                    throw SysException();
                }
            }

            ids_safe = true;
        }
        catch (SysException&)
        {
            log.add_entry(
                MessageLog::log_level::ALERT,
                "Adjusting the process' user/group ids failed"
            );
        }
        return ids_safe;
    }

    void init_node_name(std::string& node_name)
    {
        std::unique_ptr<struct utsname> uname_buffer(new struct utsname);
        int rc = uname(uname_buffer.get());
        if (rc == 0)
        {
            node_name = uname_buffer->nodename;
        }
    }

    std::string get_build_platform()
    {
        return std::string("macOS");
    }

    std::string get_kernel_info()
    {
        struct utsname os_info;
        int rc = uname(&os_info);
        std::string kernel_info;
        kernel_info.reserve(100);
        if (rc == 0)
        {
            kernel_info.append(os_info.sysname);
            kernel_info.append(" ");
            kernel_info.append(os_info.release);
        }
        else
        {
            kernel_info = "Darwin (unknown version)";
        }
        return kernel_info;
    }
}
