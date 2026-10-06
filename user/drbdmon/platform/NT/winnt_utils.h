#ifndef WINNT_UTILS_H
#define WINNT_UTILS_H

#include <cstddef>
#include <memory>
#include <string>

extern "C"
{
    #include <windows.h>
}

namespace winnt
{
    void safe_close_handle_ptr(HANDLE* const os_handle) noexcept;

    // Converts UTF-16 text to UTF-8
    // Returns false and leaves the output empty if the input is not valid UTF-16
    // @throws std::bad_alloc
    bool utf16_to_utf8(const wchar_t* const input, const size_t input_length, std::string& output);

    // Converts UTF-8 text to UTF-16, e.g. for passing a path to the ...W variants of the Windows API functions
    // Returns false and leaves the output empty if the input is not valid UTF-8
    // @throws std::bad_alloc
    bool utf8_to_utf16(const std::string& input, std::wstring& output);

    // Manages the lifetime of a PROC_THREAD_ATTRIBUTE_LIST
    //
    // The caller allocates the attribute list's buffer. DeleteProcThreadAttributeList() only releases
    // the list's contents, it does not, and could not, deallocate the buffer, because it does not know
    // how the buffer was allocated. Therefore, the list is deleted in the destructor's body, and the
    // buffer is deallocated afterwards, when list_mgr is destroyed.
    //
    // The list is initialized by init(), so that each caller can report a failure using its own
    // exception type.
    class ProcThreadAttrList
    {
      public:
        ProcThreadAttrList() noexcept;
        ~ProcThreadAttrList() noexcept;

        // Initializes the list for the specified number of attributes
        // Returns false if the list could not be initialized, attr_list remains nullptr in this case
        // @throws std::bad_alloc
        bool init(const DWORD attr_count);

        ProcThreadAttrList(const ProcThreadAttrList& orig) = delete;
        ProcThreadAttrList& operator=(const ProcThreadAttrList& orig) = delete;
        ProcThreadAttrList(ProcThreadAttrList&& orig) = delete;
        ProcThreadAttrList& operator=(ProcThreadAttrList&& orig) = delete;

        LPPROC_THREAD_ATTRIBUTE_LIST attr_list {nullptr};

      private:
        std::unique_ptr<char[]> list_mgr;
    };
}

#endif /* WINNT_UTILS_H */
