#include <platform/NT/SystemApiImpl.h>
// Include EventsIo first; collisions with Windows data structure names otherwise (MouseEvent...)
#include <platform/NT/EventsIo.h>
#include <platform/NT/EventsSourceSpawner.h>
#include <subprocess/NT/SubProcessNt.h>
#include <platform/NT/TermSizeImpl.h>
#include <platform/NT/TerminalControlImpl.h>
#include <platform/NT/TermSizeImpl.h>
#include <platform/NT/DisplayIoImpl.h>
#include <platform/NT/IntervalTimerImpl.h>
#include <platform/NT/winnt_utils.h>
#include <platform/IoException.h>
#include <memory>
#include <stdexcept>
#include <string>
#include <cwchar>

extern "C"
{
    #ifndef NOMINMAX
        #define NOMINMAX
    #endif
    #include <windows.h>
    #include <winternl.h>
    #include <userenv.h>
    #include <shlobj.h>
    #include <shlwapi.h>
    #include <objbase.h>
}


const char* const   NtApi::CONFIG_FILE_NAME     = "drbdmon.ces";
const char* const   NtApi::CONFIG_FILE_DIR      = "DRBDmon";

NtApi::NtApi()
{
}

NtApi::~NtApi() noexcept
{
}

std::unique_ptr<EventsSource> NtApi::create_events_source(MessageLog& msg_log)
{
    return std::unique_ptr<EventsSource>(dynamic_cast<EventsSource*> (new EventsSourceSpawner(msg_log)));
}

std::unique_ptr<CoreIo> NtApi::create_core_io(EventsSource& evt_source)
{
    return std::unique_ptr<CoreIo>(dynamic_cast<CoreIo*> (new EventsIo(evt_source)));
}

std::unique_ptr<SubProcess> NtApi::create_subprocess_handler(SubProcessObserver* const observer_ref)
{
    return std::unique_ptr<SubProcess>(dynamic_cast<SubProcess*> (new SubProcessNt(observer_ref)));
}

std::unique_ptr<TerminalControl> NtApi::create_terminal_control()
{
    return std::unique_ptr<TerminalControl>(dynamic_cast<TerminalControl*> (new TerminalControlImpl()));
}

std::unique_ptr<IntervalTimer> NtApi::create_interval_timer(
    MessageLog&         msg_log,
    const std::uint16_t interval_msec
)
{
    return std::unique_ptr<IntervalTimer>(
        dynamic_cast<IntervalTimer*> (new IntervalTimerImpl(msg_log, interval_msec))
    );
}

std::unique_ptr<TermSize> NtApi::create_term_size_handler()
{
    return std::unique_ptr<TermSize>(dynamic_cast<TermSize*> (new TermSizeImpl()));
}

std::unique_ptr<DisplayIo> NtApi::create_display_io()
{
    const HANDLE stdout_handle = GetStdHandle(STD_OUTPUT_HANDLE);
    return std::unique_ptr<DisplayIo>(
        dynamic_cast<DisplayIo*> (new DisplayIoImpl(stdout_handle))
    );
}

std::string NtApi::get_config_file_dir()
{
    std::string path;
    bool have_path = false;

    PWSTR app_data_path = nullptr;
    HRESULT dir_rc = SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &app_data_path);
    if (dir_rc == S_OK && app_data_path != nullptr)
    {
        try
        {
            // Paths are UTF-8 encoded outside of the platform specific code.
            // A path that is not valid UTF-16 fails the conversion, for path security.
            have_path = winnt::utf16_to_utf8(app_data_path, std::wcslen(app_data_path), path);
        }
        catch (std::bad_alloc&)
        {
            CoTaskMemFree(app_data_path);
            throw;
        }
    }

    if (app_data_path != nullptr)
    {
        CoTaskMemFree(app_data_path);
    }

    if (!have_path)
    {
        throw IoException("Cannot determine the %LOCALAPPDATA% path");
    }

    path.append(1, '\\');
    path.append(CONFIG_FILE_DIR);

    return path;
}

std::string NtApi::get_config_file_path()
{
    std::string path = get_config_file_dir();

    path.append(1, '\\');
    path.append(CONFIG_FILE_NAME);

    return path;
}

void NtApi::prepare_save_config_file()
{
    std::string path = get_config_file_dir();

    const bool path_exists = is_file_accessible(path.c_str());
    if (!path_exists)
    {
        std::wstring api_path;
        const bool path_created = winnt::utf8_to_utf16(path, api_path) &&
                                  CreateDirectoryW(api_path.c_str(), nullptr) != 0;
        if (!path_created)
        {
            throw IoException("Cannot create configuration directory");
        }
    }
}

std::string NtApi::file_name_for_path(const std::string path) const
{
    std::string file_name;
    const size_t split_idx = path.rfind('\\');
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

// @throws std::bad_alloc
bool NtApi::is_file_accessible(const char* const file_path) const
{
    std::wstring api_path;
    return winnt::utf8_to_utf16(std::string(file_path), api_path) && PathFileExistsW(api_path.c_str()) != 0;
}

namespace system_api
{
    constexpr size_t MAX_COMPUTER_NAME_LENGTH = 256;

    typedef NTSTATUS (WINAPI* RtlGetVersion_t)(PRTL_OSVERSIONINFOW);

    std::unique_ptr<SystemApi> create_system_api()
    {
        return std::unique_ptr<SystemApi>(dynamic_cast<SystemApi*> (new NtApi()));
    }

    bool init_security(MessageLog& log)
    {
        // No-op on NT, there is no mechanism like Unix setuid for a process to gain privileges when
        // it is started by an unprivileged user
        return true;
    }

    void init_node_name(std::string& node_name)
    {
        node_name.clear();
        try
        {
            // The DNS host name matches what uname() reports as the node name on Linux,
            // while the NetBIOS name is upper case and limited to 15 characters
            std::unique_ptr<wchar_t[]> name_buffer(new wchar_t[MAX_COMPUTER_NAME_LENGTH]);
            DWORD length = static_cast<DWORD> (MAX_COMPUTER_NAME_LENGTH);
            BOOL rc = GetComputerNameExW(ComputerNameDnsHostname, name_buffer.get(), &length);
            if (rc != FALSE)
            {
                if (length >= 1 && length < MAX_COMPUTER_NAME_LENGTH)
                {
                    // Leaves node_name empty if the conversion fails
                    static_cast<void> (winnt::utf16_to_utf8(name_buffer.get(), length, node_name));
                }
            }
        }
        catch (std::bad_alloc&)
        {
            node_name.clear();
        }
    }

    std::string get_build_platform()
    {
        return std::string("Windows");
    }

    std::string get_kernel_info()
    {
        std::string kernel_info;
        kernel_info.reserve(100);
        HMODULE mod_ntdll = GetModuleHandleW(L"ntdll.dll");
        if (mod_ntdll != nullptr)
        {
            RTL_OSVERSIONINFOEXW os_info = { sizeof (os_info) };
            RtlGetVersion_t fn_RtlGetVersion = reinterpret_cast<RtlGetVersion_t> (
                GetProcAddress(mod_ntdll, "RtlGetVersion")
            );
            if (fn_RtlGetVersion != nullptr)
            {
                NTSTATUS rc = fn_RtlGetVersion(reinterpret_cast<PRTL_OSVERSIONINFOW> (&os_info));
                if (rc == 0)
                {
                    kernel_info.append("NT ");
                    kernel_info.append(std::to_string(static_cast<unsigned long> (os_info.dwMajorVersion)));
                    kernel_info.append(".");
                    kernel_info.append(std::to_string(static_cast<unsigned long> (os_info.dwMinorVersion)));
                    kernel_info.append(".");
                    kernel_info.append(std::to_string(static_cast<unsigned long> (os_info.dwBuildNumber)));
                }
            }
        }
        if (kernel_info.empty())
        {
            kernel_info.append("NT (unknown version)");
        }
        return kernel_info;
    }
}
