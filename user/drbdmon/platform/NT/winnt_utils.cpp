#include <platform/NT/winnt_utils.h>
#include <platform/time_utils.h>
#include <climits>
#include <utility>

bool time_utils::to_utc_fields(const std::time_t time_value, std::tm& fields) noexcept
{
    // Microsoft's gmtime_s: destination first, returns 0 on success
    // (unlike C11 Annex K's gmtime_s, which has the reverse argument order)
    return gmtime_s(&fields, &time_value) == 0;
}

namespace winnt
{
    void safe_close_handle_ptr(HANDLE* const os_handle) noexcept
    {
        if (os_handle != nullptr)
        {
            if (*os_handle != nullptr && *os_handle != INVALID_HANDLE_VALUE)
            {
                CloseHandle(*os_handle);
                *os_handle = INVALID_HANDLE_VALUE;
            }
        }
    }

    // @throws std::bad_alloc
    bool utf16_to_utf8(const wchar_t* const input, const size_t input_length, std::string& output)
    {
        output.clear();
        bool success = (input_length == 0);
        if (input_length >= 1 && input_length <= static_cast<size_t> (INT_MAX))
        {
            const int input_size = static_cast<int> (input_length);
            // WC_ERR_INVALID_CHARS fails the conversion if the input is not valid UTF-16, instead of
            // replacing invalid characters. WC_NO_BEST_FIT_CHARS cannot be used with CP_UTF8.
            const int output_size = WideCharToMultiByte(
                CP_UTF8,                // Convert to UTF-8
                WC_ERR_INVALID_CHARS,   // Fail on invalid input
                input,                  // UTF-16 input
                input_size,             // input length, without a null terminator
                nullptr,                // UTF-8 output, not used
                0,                      // output length, 0 to determine required buffer size
                nullptr,                // default character, must be nullptr for CP_UTF8
                nullptr                 // default character use flag, must be nullptr for CP_UTF8
            );
            if (output_size > 0)
            {
                output.resize(static_cast<size_t> (output_size));
                const int conv_length = WideCharToMultiByte(
                    CP_UTF8,
                    WC_ERR_INVALID_CHARS,
                    input,
                    input_size,
                    &(output[0]),
                    output_size,
                    nullptr,
                    nullptr
                );
                success = (conv_length == output_size);
                if (!success)
                {
                    output.clear();
                }
            }
        }
        return success;
    }

    // @throws std::bad_alloc
    bool utf8_to_utf16(const std::string& input, std::wstring& output)
    {
        output.clear();
        const size_t input_length = input.length();
        bool success = (input_length == 0);
        if (input_length >= 1 && input_length <= static_cast<size_t> (INT_MAX))
        {
            const int input_size = static_cast<int> (input_length);
            // MB_ERR_INVALID_CHARS fails the conversion if the input is not valid UTF-8, instead of
            // replacing invalid characters
            const int output_size = MultiByteToWideChar(
                CP_UTF8,                // Convert from UTF-8
                MB_ERR_INVALID_CHARS,   // Fail on invalid input
                input.c_str(),          // UTF-8 input
                input_size,             // input length, without a null terminator
                nullptr,                // UTF-16 output, not used
                0                       // output length, 0 to determine required buffer size
            );
            if (output_size > 0)
            {
                output.resize(static_cast<size_t> (output_size));
                const int conv_length = MultiByteToWideChar(
                    CP_UTF8,
                    MB_ERR_INVALID_CHARS,
                    input.c_str(),
                    input_size,
                    &(output[0]),
                    output_size
                );
                success = (conv_length == output_size);
                if (!success)
                {
                    output.clear();
                }
            }
        }
        return success;
    }

    ProcThreadAttrList::ProcThreadAttrList() noexcept
    {
    }

    ProcThreadAttrList::~ProcThreadAttrList() noexcept
    {
        // Only an initialized list must be deleted
        if (attr_list != nullptr)
        {
            DeleteProcThreadAttributeList(attr_list);
        }
    }

    // @throws std::bad_alloc
    bool ProcThreadAttrList::init(const DWORD attr_count)
    {
        bool success = false;
        if (attr_list == nullptr)
        {
            // Determines the required size, fails with ERROR_INSUFFICIENT_BUFFER
            SIZE_T list_size = 0;
            static_cast<void> (InitializeProcThreadAttributeList(nullptr, attr_count, 0, &list_size));

            std::unique_ptr<char[]> buffer(new char[list_size]);
            LPPROC_THREAD_ATTRIBUTE_LIST list = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST> (buffer.get());
            success = InitializeProcThreadAttributeList(list, attr_count, 0, &list_size) != 0;
            if (success)
            {
                // Otherwise, the buffer is deallocated when leaving scope, and attr_list remains nullptr,
                // so that the destructor does not call DeleteProcThreadAttributeList() for the
                // uninitialized list
                list_mgr = std::move(buffer);
                attr_list = list;
            }
        }
        return success;
    }
}
