#include <platform/NT/EventsSourceSpawner.h>
#include <platform/NT/winnt_utils.h>

const char* const EventsSourceSpawner::EVENTS_PROGRAM_CMDLINE = "drbdsetup.exe events2 all";
const char* const EventsSourceSpawner::SAVED_EVENTS_PROGRAM_CMDLINE = "drbd-events-log-supplier.exe";

const DWORD EventsSourceSpawner::OUT_BUFFER_SIZE    = 0;
const DWORD EventsSourceSpawner::IN_BUFFER_SIZE     = 1048576;

EventsSourceSpawner::EventsSourceSpawner(MessageLog& log_ref):
    log(log_ref)
{
    this_proc_id = GetCurrentProcessId();

    std::string id_suffix(std::to_string(static_cast<unsigned long> (this_proc_id)));

    events_pipe_name = "\\\\.\\pipe\\DRBDmon-events.";
    events_pipe_name += id_suffix;

    errors_pipe_name = "\\\\.\\pipe\\DRBDmon-errors.";
    errors_pipe_name += id_suffix;
}

EventsSourceSpawner::~EventsSourceSpawner() noexcept
{
    if (events_source_proc != INVALID_HANDLE_VALUE)
    {
        TerminateProcess(events_source_proc, 1);
        winnt::safe_close_handle_ptr(&events_source_proc);
    }

    winnt::safe_close_handle_ptr(&events_pipe);
    winnt::safe_close_handle_ptr(&errors_pipe);
    winnt::safe_close_handle_ptr(&events_writer);
    winnt::safe_close_handle_ptr(&errors_writer);
}

HANDLE EventsSourceSpawner::get_events_pipe()
{
    return events_pipe;
}

HANDLE EventsSourceSpawner::get_errors_pipe()
{
    return errors_pipe;
}

// @throws std::bad_alloc, EventSourceException
void EventsSourceSpawner::spawn_source(const std::string* const save_file_path_ptr)
{
    events_pipe = create_pipe(events_pipe_name);
    errors_pipe = create_pipe(errors_pipe_name);

    events_writer = create_pipe_writer(events_pipe_name);
    errors_writer = create_pipe_writer(errors_pipe_name);

    std::unique_ptr<PROCESS_INFORMATION> cmd_proc_info_mgr(new PROCESS_INFORMATION);
    PROCESS_INFORMATION* const cmd_proc_info = cmd_proc_info_mgr.get();
    ZeroMemory(cmd_proc_info, sizeof (*cmd_proc_info));

    HANDLE inherit_handles[2];
    size_t inherit_count = 0;
    inherit_handles[inherit_count] = events_writer;
    ++inherit_count;
    inherit_handles[inherit_count] = errors_writer;
    ++inherit_count;

    winnt::ProcThreadAttrList attr_list_mgr;
    if (!attr_list_mgr.init(1) ||
        UpdateProcThreadAttribute(
            attr_list_mgr.attr_list,
            0,
            PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
            inherit_handles,
            inherit_count * sizeof (HANDLE),
            nullptr,
            nullptr
        ) == 0)
    {
        throw EventsSourceException();
    }

    std::unique_ptr<STARTUPINFOEXA> cmd_startup_info_mgr(new STARTUPINFOEXA);
    STARTUPINFOEXA* const cmd_startup_info = cmd_startup_info_mgr.get();
    ZeroMemory(cmd_startup_info, sizeof (*cmd_startup_info));

    cmd_startup_info->StartupInfo.cb = sizeof (*cmd_startup_info);
    cmd_startup_info->StartupInfo.hStdInput = INVALID_HANDLE_VALUE;
    cmd_startup_info->StartupInfo.hStdOutput = events_writer;
    cmd_startup_info->StartupInfo.hStdError = errors_writer;
    cmd_startup_info->StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    cmd_startup_info->lpAttributeList = attr_list_mgr.attr_list;

    std::string provider_cmdline;
    provider_cmdline.reserve(1024);
    if (save_file_path_ptr == nullptr || save_file_path_ptr->empty())
    {
        provider_cmdline = EVENTS_PROGRAM_CMDLINE;
    }
    else
    {
        provider_cmdline = SAVED_EVENTS_PROGRAM_CMDLINE;
        provider_cmdline.append(" \"");
        provider_cmdline.append(*save_file_path_ptr);
        provider_cmdline.append("\"");
    }

    BOOL rc = CreateProcessA(
        nullptr,
        &provider_cmdline[0],
        nullptr, // process SECURITY_ATTRIBUTES: default
        nullptr, // thread SECURITY_ATTRIBUTES: default
        TRUE, // inherit handles, restricted to the handles in the attribute list
        EXTENDED_STARTUPINFO_PRESENT, // creation flags
        nullptr, // environment: inherited if nullptr
        nullptr, // default directory: inherited
        &(cmd_startup_info->StartupInfo),
        cmd_proc_info
    );
    if (rc == 0)
    {
        winnt::safe_close_handle_ptr(&events_pipe);
        winnt::safe_close_handle_ptr(&errors_pipe);

        winnt::safe_close_handle_ptr(&events_writer);
        winnt::safe_close_handle_ptr(&errors_writer);

        throw EventsSourceException();
    }
    else
    {
        winnt::safe_close_handle_ptr(&(cmd_proc_info->hThread));
        events_source_proc = cmd_proc_info->hProcess;
    }

    winnt::safe_close_handle_ptr(&events_writer);
    winnt::safe_close_handle_ptr(&errors_writer);
}

void EventsSourceSpawner::cleanup_child_processes()
{
    if (events_source_proc != INVALID_HANDLE_VALUE)
    {
        DWORD wait_rc = WaitForSingleObject(events_source_proc, 0);
        if (wait_rc == WAIT_OBJECT_0)
        {
            winnt::safe_close_handle_ptr(&events_source_proc);
            throw EventsSourceException();
        }
    }
}

HANDLE EventsSourceSpawner::create_pipe(const std::string& pipe_name)
{
    HANDLE pipe_handle = CreateNamedPipeA(
        pipe_name.c_str(),
        PIPE_ACCESS_INBOUND | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
        1, // instances
        OUT_BUFFER_SIZE, // out buffer size
        IN_BUFFER_SIZE, // in buffer size
        0, // timeout (not used)
        nullptr
    );
    if (pipe_handle == INVALID_HANDLE_VALUE)
    {
        throw EventsSourceException();
    }
    return pipe_handle;
}

HANDLE EventsSourceSpawner::create_pipe_writer(const std::string& pipe_name)
{
    std::unique_ptr<SECURITY_ATTRIBUTES> writer_sec_attr(new SECURITY_ATTRIBUTES);
    ZeroMemory(writer_sec_attr.get(), sizeof (*writer_sec_attr));
    writer_sec_attr->nLength = sizeof (*writer_sec_attr);
    writer_sec_attr->bInheritHandle = TRUE;
    HANDLE writer_handle = CreateFileA(
        pipe_name.c_str(),
        GENERIC_WRITE,
        0, // No shared access
        writer_sec_attr.get(),
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        nullptr
    );
    if (writer_handle == INVALID_HANDLE_VALUE)
    {
        throw EventsSourceException();
    }
    return writer_handle;
}
