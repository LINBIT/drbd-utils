#include <platform/NT/InputKeyDecoder.h>

// <windows.h> defines DELETE (winnt.h) and MOUSE_EVENT (wincontypes.h) as macros,
// which collide with the KeyCodes members of the same names
#undef DELETE
#undef MOUSE_EVENT

#include <terminal/KeyCodes.h>
#include <comparators.h>

// AltGr is reported as Ctrl + Alt
constexpr DWORD CTRL_KEY_MASK   = LEFT_CTRL_PRESSED | RIGHT_CTRL_PRESSED;
constexpr DWORD ALT_KEY_MASK    = LEFT_ALT_PRESSED | RIGHT_ALT_PRESSED;

// Characters beyond this limit are ignored
constexpr std::uint32_t MAX_CHAR_CODE = 0x7F;

InputKeyDecoder::InputKeyDecoder():
    translation_map_mgr(new KeyMap(&comparators::compare<std::uint32_t>))
{
    translation_map = translation_map_mgr.get();

    try
    {
        add_entry(VK_UP, &KeyCodes::ARROW_UP);
        add_entry(VK_DOWN, &KeyCodes::ARROW_DOWN);
        add_entry(VK_LEFT, &KeyCodes::ARROW_LEFT);
        add_entry(VK_RIGHT, &KeyCodes::ARROW_RIGHT);
        add_entry(VK_HOME, &KeyCodes::HOME);
        add_entry(VK_END, &KeyCodes::END);
        add_entry(VK_INSERT, &KeyCodes::INSERT);
        add_entry(VK_DELETE, &KeyCodes::DELETE);
        add_entry(VK_PRIOR, &KeyCodes::PG_UP);
        add_entry(VK_NEXT, &KeyCodes::PG_DOWN);
        add_entry(VK_BACK, &KeyCodes::BACKSPACE);
        add_entry(VK_TAB, &KeyCodes::TAB);
        add_entry(VK_RETURN, &KeyCodes::ENTER);
        add_entry(VK_F1, &KeyCodes::FUNC_01);
        add_entry(VK_F2, &KeyCodes::FUNC_02);
        add_entry(VK_F3, &KeyCodes::FUNC_03);
        add_entry(VK_F4, &KeyCodes::FUNC_04);
        add_entry(VK_F5, &KeyCodes::FUNC_05);
        add_entry(VK_F6, &KeyCodes::FUNC_06);
        add_entry(VK_F7, &KeyCodes::FUNC_07);
        add_entry(VK_F8, &KeyCodes::FUNC_08);
        add_entry(VK_F9, &KeyCodes::FUNC_09);
        add_entry(VK_F10, &KeyCodes::FUNC_10);
        add_entry(VK_F11, &KeyCodes::FUNC_11);
        add_entry(VK_F12, &KeyCodes::FUNC_12);
    }
    catch (std::exception&)
    {
        clear_map();
        throw;
    }
}

InputKeyDecoder::~InputKeyDecoder() noexcept
{
    clear_map();
}

// The record must have been read using ReadConsoleInputW, because ReadConsoleInputA
// does not fill in record.uChar.UnicodeChar
std::uint32_t InputKeyDecoder::decode(const KEY_EVENT_RECORD& record)
{
    std::uint32_t key_code = KeyCodes::NONE;

    // Every key press is followed by a key release event, which is ignored
    if (record.bKeyDown)
    {
        const std::uint32_t nt_key = static_cast<std::uint32_t> (record.wVirtualKeyCode);
        const std::uint32_t* const value_ptr = translation_map->get(&nt_key);
        if (value_ptr != nullptr)
        {
            key_code = *value_ptr;
        }
        else
        {
            // Ignore characters typed in combination with either Ctrl or Alt, but accept characters typed
            // in combination with both, which is how AltGr is reported. Many keyboard layouts require AltGr
            // for characters like '@', '\', '|', '~', '[', ']', '{' or '}'.
            const bool ctrl_key = (record.dwControlKeyState & CTRL_KEY_MASK) != 0;
            const bool alt_key = (record.dwControlKeyState & ALT_KEY_MASK) != 0;
            if ((!ctrl_key && !alt_key) || (ctrl_key && alt_key))
            {
                // Key events that do not produce a character, such as pressing a modifier key alone,
                // have a character code of zero.
                // Characters beyond the ASCII range are ignored, because the POSIX implementation
                // receives those as single bytes of a UTF-8 sequence, rather than as single code points.
                const std::uint32_t char_code = static_cast<std::uint32_t> (record.uChar.UnicodeChar);
                if (char_code != 0 && char_code <= MAX_CHAR_CODE)
                {
                    key_code = char_code;
                }
            }
        }
    }
    return key_code;
}

// @throws std::bad_alloc, dsaext::DuplicateInsertException
void InputKeyDecoder::add_entry(const WORD nt_key, const std::uint32_t* const drbdmon_key_ptr)
{
    std::unique_ptr<std::uint32_t> key_mgr(new std::uint32_t(static_cast<std::uint32_t> (nt_key)));

    translation_map->insert(key_mgr.get(), drbdmon_key_ptr);
    key_mgr.release();
}

void InputKeyDecoder::clear_map() noexcept
{
    KeyMap::KeysIterator iter(*translation_map);
    while (iter.has_next())
    {
        const std::uint32_t* const key_ptr = iter.next();
        delete key_ptr;
    }
    translation_map->clear();
}
