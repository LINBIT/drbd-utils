#ifndef INPUTKEYDECODER_H
#define INPUTKEYDECODER_H

#include <default_types.h>
#include <new>
#include <memory>
#include <QTree.h>
#include <dsaext.h>

extern "C"
{
    #ifndef NOMINMAX
        #define NOMINMAX
    #endif
    #include <windows.h>
}

class InputKeyDecoder
{
  public:
    InputKeyDecoder();
    virtual ~InputKeyDecoder() noexcept;

    virtual std::uint32_t decode(const KEY_EVENT_RECORD& record);

  private:
    using KeyMap = QTree<const std::uint32_t, const std::uint32_t>;

    std::unique_ptr<KeyMap> translation_map_mgr;
    KeyMap* translation_map {nullptr};

    // @throws std::bad_alloc, dsaext::DuplicateInsertException
    void add_entry(const WORD nt_key, const std::uint32_t* const drbdmon_key_ptr);
    void clear_map() noexcept;
};

#endif // INPUTKEYDECODER_H
