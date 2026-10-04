#ifndef DISPLAYCOMMON_H
#define DISPLAYCOMMON_H

#include <default_types.h>
#include <terminal/ModularDisplay.h>
#include <terminal/MouseEvent.h>
#include <vector>

class DisplayCommon
{
  public:
    enum problem_mode_type : uint8_t
    {
        OFF     = 0,
        AUTO    = 1,
        LOCK    = 2
    };

    enum command_state_type : uint8_t
    {
        INPUT       = 0,
        CANCEL      = 1
    };

    struct hotkey_entry
    {
        const char* key;
        const char* label;
        // Key code that is passed to the display if the hotkey is clicked
        uint32_t    key_code;
    };

    virtual ~DisplayCommon() noexcept
    {
    }

    virtual void display_header() const = 0;
    virtual void display_page_id(const std::string& page_id) const = 0;
    virtual void display_command_line() const = 0;
    // Displays the standard hotkeys, with the display specific hotkeys inserted after the F3 hotkey.
    // The page navigation hotkey is only displayed if multi_page is set.
    virtual void display_std_hotkeys(
        const std::vector<hotkey_entry>&    extra_entries,
        const bool                          multi_page
    ) const = 0;
    // Displays as many of the specified hotkeys as fit into the hotkey bar.
    // Entries should be ordered by relevance, most relevant first.
    virtual void display_hotkeys(const std::vector<hotkey_entry>& entries) const = 0;
    // Forgets the hotkeys displayed by display_hotkeys, if the hotkey bar is used for something else
    virtual void clear_hotkeys() const = 0;
    // Returns the key code of the hotkey displayed at the specified column, or KeyCodes::NONE
    virtual uint32_t get_hotkey_at(const uint16_t column) const = 0;
    virtual void display_page_or_cursor_nav(const bool is_cursor_tracking) const = 0;
    virtual void display_page_numbers(
        const bool      is_focused,
        const uint32_t  page_nr,
        const uint32_t  page_count,
        const uint32_t  line_offset,
        const uint32_t  input_page_nr
    ) const = 0;
    // Returns the largest number of rows of a pane at the bottom of the screen, including its frame line,
    // that leaves the title bar, the header of the display and some of its content visible above the pane
    virtual uint16_t get_max_pane_rows() const noexcept = 0;
    // Displays a pane at the bottom of the screen, above the command line, with the specified number of rows,
    // including its frame line: The frame line with the title at the specified column, followed by the
    // scroll indicators, and empty text rows. Returns the row of the frame line.
    virtual uint16_t display_pane(
        const uint16_t      pane_rows,
        const char* const   title,
        const uint16_t      title_col,
        const bool          more_above,
        const bool          more_below
    ) const = 0;
    virtual void display_resource_header(uint32_t& current_line) const = 0;
    virtual void display_connection_header(uint32_t& current_line) const = 0;
    virtual void display_resource_line(uint32_t& current_line) const = 0;
    virtual void display_connection_line(uint32_t& current_line) const = 0;
    virtual void display_progress_bar(
        const uint16_t  progress,
        const uint16_t  bar_length
    ) const = 0;
    virtual uint32_t calculate_page_count(const uint32_t lines, const uint32_t lines_per_page) const = 0;
    virtual void page_navigation_cursor() const = 0;
    virtual void display_selection_mode_label(const bool is_enabled) const = 0;
    virtual void display_problem_mode_label(const bool using_problem_mode) const = 0;
    virtual problem_mode_type get_problem_mode() const noexcept = 0;
    virtual void toggle_problem_mode() noexcept = 0;
    virtual command_state_type command_line_key_pressed(
        const uint32_t  key,
        ModularDisplay& display
    ) const = 0;
    virtual void activate_command_line() const = 0;
    // Displays the commands that match the command line in a pane at the bottom of the screen
    virtual void display_command_pane() const = 0;
    // Handles mouse actions in the pane displayed by display_command_pane.
    // Returns true if the mouse action was within the pane.
    virtual bool command_pane_mouse_action(MouseEvent& mouse) const = 0;
    virtual bool execute_command(ModularDisplay& display) const = 0;
    virtual void application_idle() const = 0;
    virtual void application_working() const = 0;
};

#endif /* DISPLAYCOMMON_H */
