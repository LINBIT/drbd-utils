#include <subprocess/NT/SubProcessNt.h>
#include <platform/NT/winnt_utils.h>
#include <cstring>
#include <system_error>

std::atomic<uint64_t>   SubProcessNt::instance_id(0);

const DWORD     SubProcessNt::OUT_BUFFER_SIZE   = 0;
const DWORD     SubProcessNt::IN_BUFFER_SIZE    = 8192;

// Buffer capacity increment steps. Increment steps must be larger than the buffer size for efficient operation.
// 16 kiB, 64 kiB
const size_t    SubProcessNt::BUFFER_CAP[]      = {1UL << 14, 1UL << 16};
const size_t    SubProcessNt::BUFFER_CAP_SIZE   = sizeof (SubProcessNt::BUFFER_CAP) / sizeof (size_t);

std::unique_ptr<char[]>     SubProcessNt::env_base;
size_t                      SubProcessNt::env_base_size         {0};
Once                        SubProcessNt::env_init;

const std::function<void()> SubProcessNt::env_init_func = &SubProcessNt::env_init_impl;


SubProcessNt::SubProcessNt(SubProcessObserver* const observer_ref):
    SubProcess::SubProcess(),
    observer(observer_ref)
{
}

SubProcessNt::~SubProcessNt() noexcept
{
    safe_close_handle(&events_pipe);
    safe_close_handle(&errors_pipe);
    safe_close_handle(&events_writer);
    safe_close_handle(&errors_writer);
    safe_close_handle(&proc_handle);
    safe_close_handle(&io_port);
}

uint64_t SubProcessNt::get_pid() const noexcept
{
    proc_lock.lock();
    const uint64_t generic_pid = static_cast<uint64_t> (proc_id);
    proc_lock.unlock();
    return generic_pid;
}

void SubProcessNt::execute(const CmdLine& cmd)
{
    std::exception_ptr stored_exc;
    bool spawned = false;
    try
    {
        const uint64_t pipes_id = instance_id.fetch_add(1);
        const DWORD this_proc_id = GetCurrentProcessId();

        {
            std::string id_suffix;
            id_suffix.reserve(40);
            id_suffix.append(std::to_string(static_cast<unsigned long> (this_proc_id)));
            id_suffix.append(".");
            id_suffix.append(std::to_string(static_cast<unsigned long long> (pipes_id)));

            std::string events_pipe_name;
            events_pipe_name.reserve(80);
            events_pipe_name.append("\\\\.\\pipe\\DRBDmon-subproc-out.");
            events_pipe_name.append(id_suffix);

            std::string errors_pipe_name;
            errors_pipe_name.reserve(80);
            errors_pipe_name.append("\\\\.\\pipe\\DRBDmon-subproc-err.");
            errors_pipe_name.append(id_suffix);

            events_pipe = create_pipe(events_pipe_name);
            errors_pipe = create_pipe(errors_pipe_name);

            events_writer = create_pipe_writer(events_pipe_name);
            errors_writer = create_pipe_writer(errors_pipe_name);
        }

        // CreateIoCompletionPort() returns nullptr, not INVALID_HANDLE_VALUE, if it fails
        io_port = CreateIoCompletionPort(INVALID_HANDLE_VALUE, nullptr, 0, 0);
        if (io_port == nullptr)
        {
            // safe_close_handle() treats nullptr as an invalid handle, so io_port does not need to be reset
            throw SubProcess::Exception("I/O Error: Completion port initialization failed");
        }

        // Without the association, read_subproc_output() would never receive the results of the read operations
        if (CreateIoCompletionPort(events_pipe, io_port, events_key, 0) == nullptr ||
            CreateIoCompletionPort(errors_pipe, io_port, errors_key, 0) == nullptr)
        {
            throw SubProcess::Exception("I/O Error: Pipe registration on the completion port failed");
        }

        spawned = spawn_process(cmd, events_writer, errors_writer) != INVALID_HANDLE_VALUE;

        // The subprocess has its own copies of the writer handles
        safe_close_handle(&events_writer);
        safe_close_handle(&errors_writer);

        if (spawned)
        {
            read_subproc_output();
        }
    }
    catch (std::exception&)
    {
        stored_exc = std::current_exception();
    }

    // Close the handles on all paths, not only when the object is destroyed, because a task entry can remain
    // in the queue of finished tasks for a long time.
    // read_subproc_output() does not return or throw while read operations are outstanding, therefore, the pipes
    // can be closed safely.
    // If reading the subprocess' output failed, the subprocess may still be running. Closing the pipes
    // before waiting for the subprocess to exit ensures that it can not block indefinitely on a full pipe.
    safe_close_handle(&events_writer);
    safe_close_handle(&errors_writer);
    safe_close_handle(&events_pipe);
    safe_close_handle(&errors_pipe);

    proc_lock.lock();
    safe_close_handle(&io_port);
    proc_lock.unlock();

    if (spawned)
    {
        await_subproc_exit();
    }

    if (stored_exc != nullptr)
    {
        std::rethrow_exception(stored_exc);
    }
}

void SubProcessNt::terminate(const bool force)
{
    const int local_exit_status = exit_status.load();
    // The thread that runs execute() closes proc_handle and io_port while holding proc_lock,
    // therefore, the handles remain valid while they are used here
    proc_lock.lock();
    enable_spawn = false;
    if (proc_handle != INVALID_HANDLE_VALUE && local_exit_status == SubProcess::EXIT_STATUS_NONE)
    {
        // Termination is always forced on NT, as there is no way to gracefully shut down
        // external command line or background processes
        TerminateProcess(proc_handle, 1);

        // Child processes of the terminated process may keep the pipes open indefinitely.
        // Wake up read_subproc_output(), so that it stops waiting for more output.
        //
        // io_port must only be accessed if proc_handle is valid. execute() creates the completion port
        // before it spawns the process, and spawn_process() sets proc_handle while holding proc_lock,
        // which guarantees that a valid proc_handle seen here is accompanied by a valid io_port.
        // execute() closes io_port while holding proc_lock, before proc_handle is closed,
        // therefore, io_port must still be checked.
        if (io_port != INVALID_HANDLE_VALUE)
        {
            PostQueuedCompletionStatus(io_port, 0, wakeup_key, nullptr);
        }
    }
    proc_lock.unlock();
}

HANDLE SubProcessNt::create_pipe(const std::string& pipe_name)
{
    HANDLE pipe_handle = CreateNamedPipeA(
        pipe_name.c_str(),
        PIPE_ACCESS_INBOUND | FILE_FLAG_OVERLAPPED,
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
        1, // instances
        OUT_BUFFER_SIZE, // out buffer size
        IN_BUFFER_SIZE, // in buffer size
        0, // timeout (not used)
        nullptr
    );
    if (pipe_handle == INVALID_HANDLE_VALUE)
    {
        throw SubProcess::Exception("Pipe creation failed");
    }
    return pipe_handle;
}

HANDLE SubProcessNt::create_pipe_writer(const std::string& pipe_name)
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
        throw SubProcess::Exception("Attaching a writer to a pipe failed");
    }
    return writer_handle;
}

HANDLE SubProcessNt::spawn_process(const CmdLine& cmd, HANDLE events_writer, HANDLE errors_writer)
{
    // Set up a custom environment with additional entries
    std::unique_ptr<char[]> env_custom;
    const size_t env_additional_entry_count = cmd.get_environment_entry_count();
    if (env_additional_entry_count >= 1)
    {
        // Static initialization of the base environment for all threads
        // FIXME: Handle exceptions
        env_init.executeOnce(env_init_func);

        size_t env_additional_size = 0;
        {
            CmdLine::StringList::ValuesIterator env_iter(cmd.get_environment_entry_iterator());
            while (env_iter.has_next())
            {
                const std::string* env_entry = env_iter.next();
                env_additional_size += env_entry->length() + 1; // includes trailing null byte
            }
        }

        // Space for the additional trailing null byte that terminates a Windows environment block
        ++env_additional_size;

        std::string env_additional_str;
        env_additional_str.reserve(env_additional_size);
        {
            CmdLine::StringList::ValuesIterator env_iter(cmd.get_environment_entry_iterator());
            while (env_iter.has_next())
            {
                const std::string* env_entry = env_iter.next();
                env_additional_str.append(*env_entry);
                env_additional_str.append(1, '\0');
            }
        }
        env_additional_str.append(1, '\0');
        env_additional_size = env_additional_str.length();

        const size_t env_custom_size = env_base_size + env_additional_size;
        env_custom = std::unique_ptr<char[]> (new char[env_custom_size]);
        char* const ptr_to_env_custom = env_custom.get();
        if (env_base_size > 0 && env_base != nullptr)
        {
            std::memcpy(
                static_cast<void*> (ptr_to_env_custom),
                static_cast<const void*> (env_base.get()),
                env_base_size
            );
        }
        std::memcpy(
            static_cast<void*> (&(ptr_to_env_custom[env_base_size])),
            static_cast<const void*> (env_additional_str.c_str()),
            env_additional_size
        );
    }

    std::unique_ptr<PROCESS_INFORMATION> cmd_proc_info_mgr(new PROCESS_INFORMATION);
    PROCESS_INFORMATION* const cmd_proc_info = cmd_proc_info_mgr.get();
    ZeroMemory(cmd_proc_info, sizeof (*cmd_proc_info));

    // With bInheritHandles = TRUE, CreateProcessA() passes every inheritable handle of this process to
    // the child process, including the pipe writer handles of other SubProcessNt instances that spawn
    // processes concurrently, whose output streams would then not end before this child process exits.
    // Restrict the inherited handles to the child process' standard I/O handles.
    // The list of handles must remain valid until the attribute list is deleted, therefore, it must be
    // declared before attr_list_mgr.
    HANDLE inherit_handles[2];
    DWORD inherit_count = 0;
    inherit_handles[inherit_count] = events_writer;
    ++inherit_count;
    inherit_handles[inherit_count] = errors_writer;
    ++inherit_count;

    winnt::ProcThreadAttrList attr_list_mgr;
    if (!attr_list_mgr.init(1))
    {
        throw SubProcess::Exception("Initialization of the process attribute list failed");
    }
    if (UpdateProcThreadAttribute(
            attr_list_mgr.attr_list,
            0,
            PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
            inherit_handles,
            inherit_count * sizeof (HANDLE),
            nullptr,
            nullptr
        ) == 0)
    {
        throw SubProcess::Exception("Setting up the list of inherited handles failed");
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

    std::string exec_path;
    CmdLine::StringList::ValuesIterator arg_iter = cmd.get_argument_iterator();
    if (arg_iter.has_next())
    {
        const std::string* const arg_value = arg_iter.next();
        exec_path.append(*arg_value);
    }

    std::string command_line;
    command_line.reserve(1024);
    append_escaped(exec_path, command_line);
    while (arg_iter.has_next())
    {
        const std::string* const arg_value = arg_iter.next();
        command_line.append(" ");
        append_escaped(*arg_value, command_line);
    }

    std::unique_ptr<char[]> command_line_buffer = copy_to_buffer(command_line);

    BOOL rc = 0;
    DWORD error_code = ERROR_SUCCESS;
    proc_lock.lock();
    // enable_spawn is false if terminate() was called before the external program was started
    const bool spawn_enabled = enable_spawn;
    if (spawn_enabled)
    {
        rc = CreateProcessA(
            nullptr,
            command_line_buffer.get(),
            nullptr, // process SECURITY_ATTRIBUTES: default
            nullptr, // thread SECURITY_ATTRIBUTES: default
            TRUE, // inherit handles, restricted to the handles in the attribute list
            EXTENDED_STARTUPINFO_PRESENT, // creation flags
            env_custom.get(), // environment: inherited if nullptr
            nullptr, // default directory: inherited
            &(cmd_startup_info->StartupInfo),
            cmd_proc_info
        );
        if (rc == 0)
        {
            error_code = GetLastError();
        }
        else
        {
            safe_close_handle(&(cmd_proc_info->hThread));
            proc_handle = cmd_proc_info->hProcess;
            proc_id = cmd_proc_info->dwProcessId;
        }
    }
    proc_lock.unlock();

    if (rc != 0)
    {
        if (observer != nullptr)
        {
            observer->notify_queue_changed();
        }
    }
    else
    if (spawn_enabled)
    {
        std::string error_msg("Execution of the external program failed: ");
        if (!exec_path.empty())
        {
            error_msg += exec_path;
            error_msg += ": ";
        }
        error_msg += std::system_category().message(static_cast<int> (error_code));
        throw SubProcess::Exception(error_msg);
    }
    else
    {
        exit_status.store(EXIT_STATUS_FAILED);
        set_error_message(TERMINATED_BEFORE_START_MSG);
    }

    return proc_handle;
}

void SubProcessNt::read_subproc_output()
{
    std::unique_ptr<char[]> events_read_buffer(new char[READ_BUFFER_SIZE]);
    std::unique_ptr<char[]> errors_read_buffer(new char[READ_BUFFER_SIZE]);

    char* const events_read_buffer_ptr = events_read_buffer.get();
    char* const errors_read_buffer_ptr = errors_read_buffer.get();

    std::unique_ptr<OVERLAPPED> events_io_state(new OVERLAPPED);
    std::unique_ptr<OVERLAPPED> errors_io_state(new OVERLAPPED);

    OVERLAPPED* const events_io_state_ptr = events_io_state.get();
    ZeroMemory(events_io_state_ptr, sizeof (*events_io_state_ptr));
    OVERLAPPED* const errors_io_state_ptr = errors_io_state.get();
    ZeroMemory(errors_io_state_ptr, sizeof (*errors_io_state_ptr));

    submit_read_op(&events_pipe, events_io_state_ptr, events_read_buffer_ptr);
    submit_read_op(&errors_pipe, errors_io_state_ptr, errors_read_buffer_ptr);

    // Set when terminate() wakes up this loop, or if storing the output failed. No more read operations are
    // submitted afterwards.
    bool stop_reading = false;
    // Set if storing the output failed due to a memory allocation failure
    bool out_of_memory = false;

    // While a pipe's handle is valid, a read operation on that pipe is outstanding. That read operation
    // uses the pipe's buffer and OVERLAPPED data structure, which are deallocated when this method returns,
    // therefore, the loop must not end before the read operations on both pipes have completed.
    while (events_pipe != INVALID_HANDLE_VALUE || errors_pipe != INVALID_HANDLE_VALUE)
    {
        DWORD bytes_read = 0;
        ULONG_PTR op_key = 0;
        OVERLAPPED* op_io_state = nullptr;
        BOOL port_rc = GetQueuedCompletionStatus(
            io_port,
            &bytes_read,
            &op_key,
            &op_io_state,
            INFINITE
        );
        if (port_rc != 0)
        {
            // I/O operation result dequeued
            if (op_key == events_key || op_key == errors_key)
            {
                const bool is_events = op_key == events_key;
                HANDLE* const op_pipe = is_events ? &events_pipe : &errors_pipe;
                try
                {
                    read_completion_handler(
                        op_pipe,
                        is_events ? events_read_buffer_ptr : errors_read_buffer_ptr,
                        op_io_state,
                        is_events ? &subproc_out : &subproc_err,
                        is_events ? out_buffer_cap_idx : err_buffer_cap_idx,
                        bytes_read,
                        is_events ? SUBPROC_OUT_MAX_SIZE : SUBPROC_ERR_MAX_SIZE,
                        !stop_reading
                    );
                }
                catch (std::bad_alloc&)
                {
                    // The exception must not leave this method before the outstanding read operations have
                    // completed. read_completion_handler() did not submit another read operation on this pipe,
                    // so it can be closed. Cancel the read operation on the other pipe, if any; this loop
                    // continues until its result has been dequeued.
                    out_of_memory = true;
                    stop_reading = true;
                    safe_close_handle(op_pipe);
                    HANDLE* const other_pipe = is_events ? &errors_pipe : &events_pipe;
                    if (*other_pipe != INVALID_HANDLE_VALUE)
                    {
                        CancelIoEx(*other_pipe, nullptr);
                    }
                }
            }
            else
            if (op_key == wakeup_key && !stop_reading)
            {
                // The process was terminated. Cancel the outstanding read operations. Their results are
                // still dequeued by this loop, which closes each pipe once its read operation has completed.
                stop_reading = true;
                if (events_pipe != INVALID_HANDLE_VALUE)
                {
                    CancelIoEx(events_pipe, NULL);
                }
                if (errors_pipe != INVALID_HANDLE_VALUE)
                {
                    CancelIoEx(errors_pipe, NULL);
                }
            }
        }
        else
        {
            if (op_io_state != nullptr)
            {
                // Failed I/O operation result dequeued
                if (op_key == events_key)
                {
                    if (events_pipe != INVALID_HANDLE_VALUE)
                    {
                        CancelIoEx(events_pipe, NULL);
                    }
                    safe_close_handle(&events_pipe);
                }
                else
                if (op_key == errors_key)
                {
                    if (errors_pipe != INVALID_HANDLE_VALUE)
                    {
                        CancelIoEx(errors_pipe, NULL);
                    }
                    safe_close_handle(&errors_pipe);
                }
            }
            else
            {
                // I/O error on the completion port, nothing dequeued
                CancelIoEx(events_pipe, NULL);
                CancelIoEx(errors_pipe, NULL);
                safe_close_handle(&events_pipe);
                safe_close_handle(&errors_pipe);
            }
        }
    }

    if (out_of_memory)
    {
        throw std::bad_alloc();
    }
}

void SubProcessNt::submit_read_op(
    HANDLE*         op_handle_ptr,
    OVERLAPPED*     op_io_state,
    char* const     op_read_buffer
)
{
    const BOOL result = ReadFile(
        *op_handle_ptr,
        op_read_buffer,
        READ_BUFFER_SIZE,
        nullptr,
        op_io_state
    );
    if (result == 0)
    {
        const DWORD error_id = GetLastError();
        if (error_id != ERROR_IO_PENDING)
        {
            CancelIoEx(*op_handle_ptr, nullptr);
            safe_close_handle(op_handle_ptr);
        }
    }
}

void SubProcessNt::read_completion_handler(
    HANDLE*         op_handle_ptr,
    char*           op_read_buffer,
    OVERLAPPED*     op_io_state,
    std::string*    op_data,
    size_t&         dst_buffer_cap_idx,
    DWORD           bytes_read,
    const size_t    max_length,
    const bool      resubmit_read
)
{
    if (bytes_read >= 1)
    {
        const size_t current_length = op_data->length();
        if (current_length < max_length)
        {
            const size_t copy_length = std::min(
                static_cast<size_t> (max_length - current_length),
                static_cast<size_t> (bytes_read)
            );
            const size_t result_length = current_length + copy_length;
            if (result_length > op_data->capacity())
            {
                if (dst_buffer_cap_idx < BUFFER_CAP_SIZE)
                {
                    op_data->reserve(std::min(BUFFER_CAP[dst_buffer_cap_idx], max_length));
                    ++dst_buffer_cap_idx;
                }
                else
                {
                    op_data->reserve(max_length);
                }
            }
            op_data->append(op_read_buffer, copy_length);
        }

        if (resubmit_read)
        {
            submit_read_op(op_handle_ptr, op_io_state, op_read_buffer);
        }
        else
        {
            safe_close_handle(op_handle_ptr);
        }
    }
    else
    {
        safe_close_handle(op_handle_ptr);
    }
}

void SubProcessNt::await_subproc_exit()
{
    DWORD wait_rc = WaitForSingleObject(
        proc_handle,
        INFINITE
    );
    if (wait_rc == WAIT_OBJECT_0)
    {
        DWORD proc_exit_code = 255;
        BOOL rc = GetExitCodeProcess(proc_handle, &proc_exit_code);
        if (rc != 0)
        {
            exit_status.store(static_cast<int> (proc_exit_code));
        }
        else
        {
            exit_status.store(EXIT_STATUS_FAILED);
        }
    }
    else
    {
        exit_status.store(EXIT_STATUS_FAILED);
    }

    // terminate() uses proc_handle from another thread
    proc_lock.lock();
    safe_close_handle(&proc_handle);
    proc_lock.unlock();
}

void SubProcessNt::append_escaped(const std::string& src_text, std::string& dst_text)
{
    // FIXME: Implement escaping
    dst_text.append(src_text);
}

std::unique_ptr<char[]> SubProcessNt::copy_to_buffer(const std::string& text)
{
    const size_t text_length = text.length();
    std::unique_ptr<char[]> buffer(new char[text_length + 1]);
    if (text_length >= 1)
    {
        const char* const source_buffer = text.c_str();
        size_t idx = 0;
        while (idx < text_length)
        {
            buffer[idx] = source_buffer[idx];
            ++idx;
        }
        buffer[idx] = '\0';
    }
    return buffer;
}

void SubProcessNt::safe_close_handle(HANDLE* handle_ptr) noexcept
{
    if (*handle_ptr != INVALID_HANDLE_VALUE && *handle_ptr != nullptr)
    {
        CloseHandle(*handle_ptr);
        *handle_ptr = INVALID_HANDLE_VALUE;
    }
}

void SubProcessNt::env_init_impl()
{
    LPCH sys_env_block = GetEnvironmentStrings();
    if (sys_env_block != nullptr)
    {
        try
        {
            size_t idx = 1;
            while (sys_env_block[idx - 1] != '\0' || sys_env_block[idx] != '\0')
            {
                ++idx;
            }

            if (idx > 1)
            {
                // This is the length WITHOUT the second null byte at the end of the environment strings,
                // which is not needed anyway for the purpose of appending environment variables
                env_base_size = idx;
                env_base = std::unique_ptr<char[]> (new char[env_base_size]);
                std::memcpy(
                    static_cast<void*> (env_base.get()),
                    static_cast<const void*> (sys_env_block),
                    env_base_size
                );
            }
        }
        catch (std::exception&)
        {
            env_base_size = 0;
            env_base = nullptr;

            FreeEnvironmentStringsA(sys_env_block);

            throw;
        }
        FreeEnvironmentStringsA(sys_env_block);
    }
}
