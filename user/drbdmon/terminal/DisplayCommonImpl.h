#ifndef DISPLAYCOMMONIMPL_H
#define DISPLAYCOMMONIMPL_H

#include <default_types.h>
#include <terminal/DisplayCommon.h>
#include <terminal/ModularDisplay.h>
#include <terminal/DisplayIo.h>
#include <terminal/ComponentsHub.h>
#include <terminal/CommandInfo.h>
#include <terminal/CommandArguments.h>
#include <string>
#include <vector>

class DisplayCommonImpl : public DisplayCommon
{
  public:
    DisplayCommonImpl(const ComponentsHub& comp_hub);
    virtual ~DisplayCommonImpl() noexcept;

    virtual void display_header() const override;
    virtual void display_page_id(const std::string& page_id) const override;
    virtual void display_command_line() const override;
    virtual void display_std_hotkeys(
        const std::vector<hotkey_entry>&    extra_entries,
        const bool                          multi_page
    ) const override;
    virtual void display_hotkeys(const std::vector<hotkey_entry>& entries) const override;
    virtual void clear_hotkeys() const override;
    virtual uint32_t get_hotkey_at(const uint16_t column) const override;
    virtual void display_page_or_cursor_nav(const bool is_cursor_tracking) const override;
    virtual void display_page_numbers(
        const bool      is_focused,
        const uint32_t  page_nr,
        const uint32_t  page_count,
        const uint32_t  line_offset,
        const uint32_t  input_page_nr
    ) const override;
    virtual uint16_t get_max_pane_rows() const noexcept override;
    virtual uint16_t display_pane(
        const uint16_t      pane_rows,
        const char* const   title,
        const uint16_t      title_col,
        const bool          more_above,
        const bool          more_below
    ) const override;
    virtual void display_resource_header(uint32_t& current_line) const override;
    virtual void display_connection_header(uint32_t& current_line) const override;
    virtual void display_resource_line(uint32_t& current_line) const override;
    virtual void display_connection_line(uint32_t& current_line) const override;
    virtual void display_progress_bar(
        const uint16_t  progress,
        const uint16_t  bar_length
    ) const override;
    virtual uint32_t calculate_page_count(const uint32_t lines, const uint32_t lines_per_page) const override;
    virtual void page_navigation_cursor() const override;
    virtual void display_selection_mode_label(const bool is_enabled) const override;
    virtual void display_problem_mode_label(const bool using_problem_mode) const override;
    virtual problem_mode_type get_problem_mode() const noexcept override;
    virtual void toggle_problem_mode() noexcept override;
    virtual command_state_type command_line_key_pressed(
        const uint32_t  key,
        ModularDisplay& display
    ) const override;
    virtual void activate_command_line() const override;
    virtual void display_command_pane() const override;
    virtual bool command_pane_mouse_action(MouseEvent& mouse) const override;
    virtual bool execute_command(ModularDisplay& display) const override;
    virtual void application_idle() const override;
    virtual void application_working() const override;

  private:
    const ComponentsHub& dsp_comp_hub;
    const DisplayIo& dsp_io;

    static const size_t HOTKEY_SPACER_WIDTH {2};
    // Minimum number of rows above a pane at the bottom of the screen, for the title bar, the display's header
    // and some of its content
    static const uint16_t MIN_ROWS_ABOVE_PANE {5};

    struct hotkey_area
    {
        uint32_t    key_code;
        size_t      start_column;
        size_t      end_column;
    };

    // Positions of the hotkeys in the hotkey bar, for mouse navigation
    mutable std::vector<hotkey_area> hotkey_areas;

    // Position of a command or of a candidate for the argument in the pane that lists the commands,
    // for mouse navigation
    struct command_area
    {
        uint16_t            row;
        uint16_t            column;
        uint16_t            width;
        // The command, or nullptr for a candidate for the argument
        const CommandInfo*  command;
        // The completion of the argument, including the separator if another part of the argument must follow
        std::string         argument;
    };

    CommandArguments    cmd_args;

    // Row of the frame line of the pane that lists the commands, 0 if the pane is not displayed
    mutable uint16_t                    cmd_pane_y      {0};
    mutable std::vector<command_area>   cmd_pane_areas;

    std::string program_version;

    problem_mode_type   problem_mode    {OFF};

    void write_hotkey(const ColorTable& clr, const char* const key, const char* const label) const;
    void hotkey_spacer() const;
    bool get_command_word(size_t& word_start, size_t& word_end, bool& drbd_scope) const;
    void get_matching_commands(
        const std::string&                  word,
        const bool                          drbd_scope,
        std::vector<const CommandInfo*>&    matches
    ) const;
    bool complete_command_word(const std::string& word, const bool drbd_scope, std::string& completion) const;
    static void match_case(const std::string& word, std::string& completion);
    bool command_completion() const;
    const CommandInfo* get_typed_argument(std::string& argument) const;
    bool complete_argument_part(
        const CommandArguments::candidates_type&    candidates,
        const std::string&                          part,
        std::string&                                completion
    ) const;
    bool argument_completion() const;
    void replace_argument_part(const std::string& completion) const;
    void display_argument_candidates(
        const CommandArguments::candidates_type&    candidates,
        const std::string&                          part,
        const uint16_t                              name_width,
        const uint16_t                              columns,
        const uint16_t                              end_y,
        uint16_t&                                   current_y
    ) const;
    bool accept_completion_hint() const;
    void update_completion_hint() const;
    void display_working_indicator(const bool working) const;
    void display_command_group(
        const std::vector<const CommandInfo*>&  commands,
        const char* const                       heading,
        const std::string&                      word,
        const std::string&                      slashes,
        const bool                              detailed,
        const uint16_t                          name_width,
        const uint16_t                          syntax_width,
        const uint16_t                          columns,
        const uint16_t                          end_y,
        uint16_t&                               current_y
    ) const;
};

#endif /* DISPLAYCOMMONIMPL_H */
