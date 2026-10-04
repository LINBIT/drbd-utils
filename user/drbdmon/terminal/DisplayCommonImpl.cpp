#include <DrbdMonConsts.h>
#include <terminal/ComponentsHub.h>
#include <terminal/DisplayCommonImpl.h>
#include <terminal/ColorTable.h>
#include <terminal/DisplaySelector.h>
#include <terminal/MouseEvent.h>
#include <terminal/CharacterTable.h>
#include <terminal/DisplayIo.h>
#include <platform/Posix/AnsiControl.h>
#include <terminal/DisplayConsts.h>
#include <terminal/KeyCodes.h>
#include <terminal/InputField.h>
#include <terminal/GlobalCommands.h>
#include <terminal/GlobalCommandConsts.h>
#include <terminal/DrbdCommands.h>
#include <objects/StateFlags.h>
#include <objects/DrbdResource.h>
#include <string_transformations.h>
#include <cppdsaext/src/integerparse.h>
#include <StringTokenizer.h>
#include <bounds.h>
#include <iostream>
#include <cstring>
#include <algorithm>

DisplayCommonImpl::DisplayCommonImpl(const ComponentsHub& comp_hub):
    dsp_comp_hub(comp_hub),
    dsp_io(*(comp_hub.dsp_io)),
    cmd_args(comp_hub)
{
    program_version.reserve(80);
    program_version = DrbdMonConsts::PROGRAM_NAME;
    program_version.append(" ");
    program_version.append(DrbdMonConsts::PROJECT_VERSION);
    program_version.shrink_to_fit();
}

DisplayCommonImpl::~DisplayCommonImpl() noexcept
{
}

void DisplayCommonImpl::display_header() const
{
    const ColorTable& clr = *(dsp_comp_hub.active_color_table);

    dsp_io.write_fmt(
        "%s%s%s", clr.title_bar.c_str(), AnsiControl::ANSI_CLEAR_LINE.c_str(),
        program_version.c_str()
    );
    if (dsp_comp_hub.events_file != nullptr && !dsp_comp_hub.events_file->empty())
    {
        dsp_io.write_text(" | ");
        dsp_io.write_text(clr.alert_label.c_str());
        dsp_io.write_text("File ");
        dsp_io.write_string_field(
            *(dsp_comp_hub.events_file),
            dsp_comp_hub.term_cols - program_version.length() - 8, false
        );
    }
    else
    if (dsp_comp_hub.node_name != nullptr)
    {
        dsp_io.write_text(" | Node ");
        dsp_io.write_string_field(
            *(dsp_comp_hub.node_name),
            dsp_comp_hub.term_cols - program_version.length() - 8, false
        );
    }

    if (dsp_comp_hub.dsp_selector->can_leave_display())
    {
        // Close symbol
        dsp_io.write_text(clr.sym_close.c_str());
        dsp_io.cursor_xy(dsp_comp_hub.term_cols - 2, 1);
        dsp_io.write_text("[");
        dsp_io.write_text(dsp_comp_hub.active_character_table->sym_close.c_str());
        dsp_io.write_text("]");
    }

    dsp_io.write_text(clr.rst.c_str());
}

void DisplayCommonImpl::display_page_id(const std::string& page_id) const
{
    dsp_io.cursor_xy(1, DisplayConsts::PAGE_NAV_Y);
    dsp_io.write_text(page_id.c_str());
    dsp_io.write_text(dsp_comp_hub.active_color_table->rst.c_str());
}

void DisplayCommonImpl::display_command_line() const
{
    dsp_io.cursor_xy(1, dsp_comp_hub.term_rows - DisplayConsts::CMD_LINE_Y);
    dsp_io.write_text(dsp_comp_hub.active_color_table->cmd_label.c_str());
    dsp_io.write_text("Command ");
    dsp_io.write_text(dsp_comp_hub.active_character_table->sym_cmd_arrow.c_str());
    dsp_io.write_char(' ');
    dsp_comp_hub.command_line->display();
}

void DisplayCommonImpl::display_std_hotkeys(
    const std::vector<hotkey_entry>&    extra_entries,
    const bool                          multi_page
) const
{
    DisplayId::display_page active_page = dsp_comp_hub.dsp_selector->get_active_page();

    // Ordered by relevance, with the function keys in ascending order;
    // entries that do not fit into the hotkey bar are dropped from the end
    std::vector<hotkey_entry> entries;
    if (active_page != DisplayId::display_page::PGM_INFO && active_page != DisplayId::display_page::HELP_IDX)
    {
        if (active_page == DisplayId::display_page::HELP_VIEWER)
        {
            entries.push_back({" F1 ", " Help index ", KeyCodes::FUNC_01});
        }
        else
        {
            entries.push_back({" F1 ", " Help ", KeyCodes::FUNC_01});
        }
    }
    if (active_page != DisplayId::display_page::MAIN_MENU)
    {
        entries.push_back({" F2 ", " Main menu ", KeyCodes::FUNC_02});
    }
    entries.push_back({" F3 ", " Exit ", KeyCodes::FUNC_03});
    entries.insert(entries.end(), extra_entries.begin(), extra_entries.end());
    entries.push_back({" / ", " Command ", static_cast<uint32_t> ('/')});
    entries.push_back({" F5 ", " Refresh ", KeyCodes::FUNC_05});
    if (multi_page)
    {
        entries.push_back({" F6 ", " Go to page ", KeyCodes::FUNC_06});
    }
    if (dsp_comp_hub.dsp_selector->can_leave_display())
    {
        entries.push_back({" F10 ", " Close ", KeyCodes::FUNC_10});
    }

    display_hotkeys(entries);
}

void DisplayCommonImpl::display_hotkeys(const std::vector<hotkey_entry>& entries) const
{
    const ColorTable& clr = *(dsp_comp_hub.active_color_table);

    dsp_io.cursor_xy(1, dsp_comp_hub.term_rows);

    // Leave the last column empty, writing to the bottom right corner may scroll the terminal
    const size_t max_width = dsp_comp_hub.term_cols >= 1 ? dsp_comp_hub.term_cols - 1 : 0;
    size_t width = 0;
    hotkey_areas.clear();
    for (size_t idx = 0; idx < entries.size(); ++idx)
    {
        const size_t spacer_width = idx >= 1 ? HOTKEY_SPACER_WIDTH : 0;
        const size_t entry_width = std::strlen(entries[idx].key) + std::strlen(entries[idx].label);
        if (width + spacer_width + entry_width > max_width)
        {
            break;
        }
        if (idx >= 1)
        {
            hotkey_spacer();
        }
        write_hotkey(clr, entries[idx].key, entries[idx].label);
        hotkey_area area;
        area.key_code = entries[idx].key_code;
        area.start_column = width + spacer_width + 1;
        area.end_column = width + spacer_width + entry_width;
        hotkey_areas.push_back(area);
        width += spacer_width + entry_width;
    }

    dsp_io.write_text(clr.rst.c_str());
}

void DisplayCommonImpl::clear_hotkeys() const
{
    hotkey_areas.clear();
}

uint32_t DisplayCommonImpl::get_hotkey_at(const uint16_t column) const
{
    uint32_t key_code = KeyCodes::NONE;
    for (const hotkey_area& area : hotkey_areas)
    {
        if (column >= area.start_column && column <= area.end_column)
        {
            key_code = area.key_code;
            break;
        }
    }
    return key_code;
}

void DisplayCommonImpl::display_page_or_cursor_nav(const bool is_cursor_tracking) const
{
    if (is_cursor_tracking)
    {
        dsp_io.cursor_xy(dsp_comp_hub.term_cols - DisplayConsts::CURSOR_LABEL_X, DisplayConsts::PAGE_NAV_Y);
        dsp_io.write_text(dsp_comp_hub.active_character_table->sym_info.c_str());
        dsp_io.write_text("Cursor");
        dsp_io.cursor_xy(dsp_comp_hub.term_cols - DisplayConsts::PAGE_NAV_X, DisplayConsts::PAGE_NAV_Y);
    }
    else
    {
        dsp_io.cursor_xy(dsp_comp_hub.term_cols - DisplayConsts::PAGE_NAV_X - 1, DisplayConsts::PAGE_NAV_Y);
        dsp_io.write_text(dsp_comp_hub.active_character_table->sym_info.c_str());
    }
}

void DisplayCommonImpl::display_page_numbers(
    const bool      is_focused,
    const uint32_t  page_nr,
    const uint32_t  page_count,
    const uint32_t  line_offset,
    const uint32_t  input_page_nr
) const
{
    dsp_comp_hub.dsp_io->cursor_xy(dsp_comp_hub.term_cols - DisplayConsts::PAGE_NAV_X, DisplayConsts::PAGE_NAV_Y);
    dsp_comp_hub.dsp_io->write_text(dsp_comp_hub.active_color_table->rst.c_str());
    dsp_comp_hub.dsp_io->write_text("Page ");
    const uint32_t displayed_page_nr = (page_nr <= page_count ? page_nr : page_count);
    if (is_focused)
    {
        dsp_io.write_text(dsp_comp_hub.active_color_table->bg_text_field.c_str());
    }
    if (!is_focused || input_page_nr >= 1)
    {
        dsp_comp_hub.dsp_io->write_fmt(
            "%5lu",
            (is_focused ? static_cast<unsigned long> (input_page_nr) : static_cast<unsigned long> (displayed_page_nr))
        );
    }
    else
    {
        dsp_comp_hub.dsp_io->write_fill_char(' ', 5);
    }
    if (is_focused)
    {
        dsp_io.write_text(dsp_comp_hub.active_color_table->rst.c_str());
    }

    if (displayed_page_nr == page_nr)
    {
        dsp_io.write_char('/');
    }
    else
    {
        dsp_io.write_text(dsp_comp_hub.active_character_table->sym_last_page.c_str());
    }
    dsp_io.write_fmt("%5lu", static_cast<unsigned long> (page_count));
    if (line_offset != 0)
    {
        dsp_io.write_fmt(" +%3lu", static_cast<unsigned long> (line_offset));
    }
}

uint16_t DisplayCommonImpl::get_max_pane_rows() const noexcept
{
    // Rows between the title bar and the command line
    const uint16_t available_rows = dsp_comp_hub.term_rows > DisplayConsts::CMD_LINE_Y + 2 ?
        dsp_comp_hub.term_rows - DisplayConsts::CMD_LINE_Y - 1 : 1;
    return available_rows > MIN_ROWS_ABOVE_PANE ? available_rows - MIN_ROWS_ABOVE_PANE : 1;
}

uint16_t DisplayCommonImpl::display_pane(
    const uint16_t      pane_rows,
    const char* const   title,
    const uint16_t      title_col,
    const bool          more_above,
    const bool          more_below
) const
{
    const ColorTable& clr = *(dsp_comp_hub.active_color_table);
    const CharacterTable& chr = *(dsp_comp_hub.active_character_table);

    const uint16_t pane_y = static_cast<uint16_t> (dsp_comp_hub.term_rows - DisplayConsts::CMD_LINE_Y - pane_rows);

    dsp_io.cursor_xy(1, pane_y);
    dsp_io.write_text(clr.rst.c_str());
    dsp_io.write_text(clr.menu_frame.c_str());
    dsp_io.write_fill_seq(chr.frame_hrz, dsp_comp_hub.term_cols);
    dsp_io.cursor_xy(title_col, pane_y);
    dsp_io.write_text(clr.menu_title.c_str());
    dsp_io.write_text(title);
    dsp_io.write_text(clr.rst.c_str());
    dsp_io.write_text(clr.menu_frame.c_str());
    dsp_io.write_text(more_above ? chr.frame_more_above.c_str() : chr.frame_hrz.c_str());
    dsp_io.write_text(more_below ? chr.frame_more_below.c_str() : chr.frame_hrz.c_str());
    dsp_io.write_text(clr.rst.c_str());

    for (uint16_t row_y = pane_y + 1; row_y < pane_y + pane_rows; ++row_y)
    {
        dsp_io.cursor_xy(1, row_y);
        dsp_io.write_text(dsp_comp_hub.ansi_ctl->ANSI_CLEAR_LINE.c_str());
    }
    return pane_y;
}

void DisplayCommonImpl::display_resource_header(uint32_t& current_line) const
{
    dsp_io.cursor_xy(1, current_line);
    dsp_io.write_text(dsp_comp_hub.active_color_table->list_header.c_str());
    dsp_io.write_text(dsp_comp_hub.ansi_ctl->ANSI_CLEAR_LINE.c_str());

    dsp_io.cursor_xy(1, current_line);
    dsp_io.write_text("   R Resource");
    dsp_io.cursor_xy(dsp_comp_hub.term_cols - 26, current_line);
    dsp_io.write_fmt("  %s", "Volumes");

    dsp_io.cursor_xy(dsp_comp_hub.term_cols - 12, current_line);
    dsp_io.write_fmt("  %s", "Conn");

    dsp_io.cursor_xy(dsp_comp_hub.term_cols - 4, current_line);
    dsp_io.write_text("Qrm");

    dsp_io.write_text(dsp_comp_hub.active_color_table->rst.c_str());

    ++current_line;
}

void DisplayCommonImpl::display_connection_header(uint32_t& current_line) const
{
    dsp_io.cursor_xy(1, current_line);
    dsp_io.write_text(dsp_comp_hub.active_color_table->list_header.c_str());
    dsp_io.write_text(dsp_comp_hub.ansi_ctl->ANSI_CLEAR_LINE.c_str());

    dsp_io.cursor_xy(1, current_line);
    dsp_io.write_text("   R Connection");

    dsp_io.cursor_xy(dsp_comp_hub.term_cols - 29, current_line);
    dsp_io.write_text("ConnState");

    dsp_io.cursor_xy(dsp_comp_hub.term_cols - 13, current_line);
    dsp_io.write_text("  Volumes");

    dsp_io.write_text(dsp_comp_hub.active_color_table->rst.c_str());

    ++current_line;
}

void DisplayCommonImpl::display_resource_line(uint32_t& current_line) const
{
    dsp_io.cursor_xy(1, current_line);
    DrbdResource* const rsc = dsp_comp_hub.get_monitor_resource();
    if (rsc != nullptr)
    {
        dsp_io.cursor_xy(1, current_line);
        const std::string& rsc_name = rsc->get_name();

        const bool has_mark_state   = rsc->has_mark_state();
        const bool has_alert_state  = rsc->has_alert_state();
        const bool has_warn_state   = rsc->has_warn_state();

        dsp_io.write_char(' ');

        // Alert symbol
        if (has_mark_state || has_alert_state)
        {
            dsp_io.write_text(dsp_comp_hub.active_color_table->alert.c_str());
            dsp_io.write_text(dsp_comp_hub.active_character_table->sym_alert.c_str());
            dsp_io.write_text(dsp_comp_hub.active_color_table->rst_fg.c_str());
            dsp_io.write_text(dsp_comp_hub.active_color_table->rst.c_str());
        }
        else
        if (has_warn_state)
        {
            dsp_io.write_text(dsp_comp_hub.active_color_table->warn.c_str());
            dsp_io.write_text(dsp_comp_hub.active_character_table->sym_warn.c_str());
            dsp_io.write_text(dsp_comp_hub.active_color_table->rst_fg.c_str());
            dsp_io.write_text(dsp_comp_hub.active_color_table->rst.c_str());
        }
        else
        {
            dsp_io.write_char(' ');
        }

        dsp_io.write_char(' ');

        // Resource role symbol
        {
            const DrbdResource::resource_role rsc_role = rsc->get_role();
            if (rsc_role == DrbdResource::resource_role::PRIMARY)
            {
                dsp_io.write_text(dsp_comp_hub.active_character_table->sym_pri.c_str());
            }
            else
            if (rsc_role == DrbdResource::resource_role::SECONDARY)
            {
                dsp_io.write_text(dsp_comp_hub.active_character_table->sym_sec.c_str());
            }
            else
            {
                dsp_io.write_text(dsp_comp_hub.active_color_table->warn.c_str());
                dsp_io.write_text(dsp_comp_hub.active_character_table->sym_unknown.c_str());
                dsp_io.write_text(dsp_comp_hub.active_color_table->rst_fg.c_str());
                dsp_io.write_text(dsp_comp_hub.active_color_table->rst.c_str());
            }
        }

        dsp_io.write_char(' ');

        if (has_mark_state || has_alert_state)
        {
            dsp_io.write_text(dsp_comp_hub.active_color_table->alert.c_str());
        }
        else
        if (has_warn_state)
        {
            dsp_io.write_text(dsp_comp_hub.active_color_table->warn.c_str());
        }
        else
        {
            dsp_io.write_text(dsp_comp_hub.active_color_table->rsc_name.c_str());
        }

        // Resource name field (starts at column 6)
        dsp_io.write_string_field(rsc_name, dsp_comp_hub.term_cols - 33, true);

        dsp_io.write_text(dsp_comp_hub.active_color_table->rst.c_str());
        dsp_io.write_char(' ');

        // Volumes status fields
        {
            const uint16_t vlm_count = rsc->get_volume_count();
            bool have_vlm_alerts = false;
            uint16_t norm_count = 0;
            if (has_mark_state)
            {
                DrbdResource::VolumesIterator vlm_iter = rsc->volumes_iterator();
                while (vlm_iter.has_next())
                {
                    const DrbdVolume* const vlm = vlm_iter.next();
                    if (!(vlm->has_alert_state() || vlm->has_warn_state() || vlm->has_mark_state()))
                    {
                        ++norm_count;
                    }
                    else
                    if (vlm->has_alert_state())
                    {
                        have_vlm_alerts = true;
                    }
                }
            }
            else
            {
                norm_count = vlm_count;
            }

            if (vlm_count == norm_count)
            {
                dsp_io.write_char(' ');
            }
            else
            if (have_vlm_alerts)
            {
                dsp_io.write_text(dsp_comp_hub.active_color_table->alert.c_str());
                dsp_io.write_text(dsp_comp_hub.active_character_table->sym_alert.c_str());
                dsp_io.write_text(dsp_comp_hub.active_color_table->rst.c_str());
            }
            else
            {
                dsp_io.write_text(dsp_comp_hub.active_color_table->warn.c_str());
                dsp_io.write_text(dsp_comp_hub.active_character_table->sym_warn.c_str());
                dsp_io.write_text(dsp_comp_hub.active_color_table->rst.c_str());
            }

            dsp_io.write_text(dsp_comp_hub.active_color_table->vlm_count.c_str());
            dsp_io.write_char(' ');

            dsp_io.write_fmt("%5u/%5u", static_cast<unsigned int> (norm_count), static_cast<unsigned int> (vlm_count));
            dsp_io.write_text(dsp_comp_hub.active_color_table->rst.c_str());
        }

        dsp_io.write_char(' ');

        // Connections status fields
        {
            const uint8_t con_count = rsc->get_connection_count();
            bool have_con_alerts = false;
            bool have_con_warnings = false;
            uint8_t norm_count = 0;
            if (has_mark_state)
            {
                DrbdResource::ConnectionsIterator con_iter = rsc->connections_iterator();
                while (con_iter.has_next())
                {
                    const DrbdConnection* const con = con_iter.next();
                    if (con->has_alert_state())
                    {
                        have_con_alerts = true;
                    }
                    else
                    {
                        if (con->has_warn_state() || con->has_mark_state())
                        {
                            have_con_warnings = true;
                        }
                        ++norm_count;
                    }
                }
            }
            else
            {
                norm_count = con_count;
            }

            if (have_con_alerts)
            {
                dsp_io.write_text(dsp_comp_hub.active_color_table->alert.c_str());
                dsp_io.write_text(dsp_comp_hub.active_character_table->sym_alert.c_str());
                dsp_io.write_text(dsp_comp_hub.active_color_table->rst.c_str());
            }
            else
            if (have_con_warnings)
            {
                dsp_io.write_text(dsp_comp_hub.active_color_table->warn.c_str());
                dsp_io.write_text(dsp_comp_hub.active_character_table->sym_warn.c_str());
                dsp_io.write_text(dsp_comp_hub.active_color_table->rst.c_str());
            }
            else
            {
                dsp_io.write_char(' ');
            }

            dsp_io.write_text(dsp_comp_hub.active_color_table->con_count.c_str());
            dsp_io.write_char(' ');

            dsp_io.write_fmt("%2u/%2u", static_cast<unsigned int> (norm_count), static_cast<unsigned int> (con_count));
            dsp_io.write_text(dsp_comp_hub.active_color_table->rst.c_str());
        }

        dsp_io.write_char(' ');

        // Quorum status field
        if (rsc->has_quorum_alert())
        {
            dsp_io.write_text(dsp_comp_hub.active_color_table->alert.c_str());
            dsp_io.write_char('N');
            dsp_io.write_text(dsp_comp_hub.active_color_table->rst.c_str());
        }
        else
        {
            dsp_io.write_char('Y');
        }
        dsp_io.write_text("  ");

        dsp_io.write_text(dsp_comp_hub.active_color_table->rst.c_str());
    }
    else
    {
        if (dsp_comp_hub.dsp_shared->monitor_rsc.empty())
        {
            dsp_io.write_text(dsp_comp_hub.active_color_table->warn.c_str());
            dsp_io.write_text("No selected resource");
            dsp_io.write_text(dsp_comp_hub.active_color_table->rst.c_str());
        }
        else
        {
            dsp_io.write_text(dsp_comp_hub.active_color_table->rst.c_str());
            dsp_io.write_text("UNKN ");
            dsp_io.write_string_field(dsp_comp_hub.dsp_shared->monitor_rsc, dsp_comp_hub.term_cols - 33, false);
        }
    }

    ++current_line;
}

void DisplayCommonImpl::display_connection_line(uint32_t& current_line) const
{
    dsp_io.cursor_xy(1, current_line);
    DrbdResource* const rsc = dsp_comp_hub.get_monitor_resource();
    if (rsc != nullptr)
    {
        if (!dsp_comp_hub.dsp_shared->monitor_con.empty())
        {
            DrbdConnection* const con = rsc->get_connection(dsp_comp_hub.dsp_shared->monitor_con);
            if (con != nullptr)
            {
                const bool has_mark_state   = con->has_mark_state();
                const bool has_alert_state  = con->has_alert_state();
                const bool has_warn_state   = con->has_warn_state();

                const std::string& con_name = con->get_name();

                dsp_io.write_text(dsp_comp_hub.active_color_table->rst.c_str());
                dsp_io.write_text(dsp_comp_hub.ansi_ctl->ANSI_CLEAR_LINE.c_str());

                dsp_io.write_char(' ');

                if (has_alert_state)
                {
                    dsp_io.write_text(dsp_comp_hub.active_color_table->alert.c_str());
                    dsp_io.write_text(dsp_comp_hub.active_character_table->sym_alert.c_str());
                    dsp_io.write_text(dsp_comp_hub.active_color_table->rst.c_str());
                }
                else
                if (has_mark_state || has_warn_state)
                {
                    dsp_io.write_text(dsp_comp_hub.active_color_table->warn.c_str());
                    dsp_io.write_text(dsp_comp_hub.active_character_table->sym_warn.c_str());
                    dsp_io.write_text(dsp_comp_hub.active_color_table->rst.c_str());
                }
                else
                {
                    dsp_io.write_char(' ');
                }

                dsp_io.write_char(' ');

                // Connection/peer role
                DrbdConnection::resource_role peer_role = con->get_role();
                if (peer_role == DrbdConnection::resource_role::PRIMARY)
                {
                    dsp_io.write_text(dsp_comp_hub.active_character_table->sym_pri.c_str());
                }
                else
                if (peer_role == DrbdConnection::resource_role::SECONDARY)
                {
                    dsp_io.write_text(dsp_comp_hub.active_character_table->sym_sec.c_str());
                }
                else
                {
                    dsp_io.write_text(dsp_comp_hub.active_color_table->warn.c_str());
                    dsp_io.write_text(dsp_comp_hub.active_character_table->sym_unknown.c_str());
                    dsp_io.write_text(dsp_comp_hub.active_color_table->rst_fg.c_str());
                }

                dsp_io.write_char(' ');

                // Connection name
                if (!(has_mark_state || has_alert_state || has_warn_state))
                {
                    dsp_io.write_text(dsp_comp_hub.active_color_table->con_name.c_str());
                }
                else
                {
                    dsp_io.write_text(dsp_comp_hub.active_color_table->alert.c_str());
                }
                dsp_io.write_string_field(con_name, dsp_comp_hub.term_cols - 34, false);

                dsp_io.cursor_xy(dsp_comp_hub.term_cols - 29, current_line);
                if (con->has_connection_alert())
                {
                    dsp_io.write_text(dsp_comp_hub.active_color_table->alert.c_str());
                }
                else
                if (has_mark_state || has_warn_state)
                {
                    dsp_io.write_text(dsp_comp_hub.active_color_table->warn.c_str());
                }
                else
                {
                    dsp_io.write_text(dsp_comp_hub.active_color_table->norm.c_str());
                }
                dsp_io.write_text(con->get_connection_state_label());

                dsp_io.cursor_xy(dsp_comp_hub.term_cols - 13, current_line);
                // Peer volume count
                {
                    bool have_vlm_alerts = false;
                    const uint16_t vlm_count = con->get_volume_count();
                    uint16_t norm_count = 0;
                    if (has_mark_state)
                    {
                        DrbdConnection::VolumesIterator vlm_iter = con->volumes_iterator();
                        while (vlm_iter.has_next())
                        {
                            DrbdVolume* const vlm = vlm_iter.next();
                            if (!(vlm->has_alert_state() || vlm->has_mark_state() || vlm->has_warn_state()))
                            {
                                ++norm_count;
                            }
                            if (vlm->has_alert_state())
                            {
                                have_vlm_alerts = true;
                            }
                        }
                    }
                    else
                    {
                        norm_count = vlm_count;
                    }

                    if (vlm_count == norm_count)
                    {
                        dsp_io.write_char(' ');
                    }
                    else
                    if (have_vlm_alerts)
                    {
                        dsp_io.write_text(dsp_comp_hub.active_color_table->alert.c_str());
                        dsp_io.write_text(dsp_comp_hub.active_character_table->sym_alert.c_str());
                        dsp_io.write_text(dsp_comp_hub.active_color_table->rst.c_str());
                    }
                    else
                    {
                        dsp_io.write_text(dsp_comp_hub.active_color_table->warn.c_str());
                        dsp_io.write_text(dsp_comp_hub.active_character_table->sym_warn.c_str());
                        dsp_io.write_text(dsp_comp_hub.active_color_table->rst.c_str());
                    }
                    dsp_io.write_fmt(
                        " %5u/%5u", static_cast<unsigned int> (norm_count), static_cast<unsigned int> (vlm_count)
                    );
                    dsp_io.write_text(dsp_comp_hub.active_color_table->rst.c_str());
                }

                dsp_io.write_text(dsp_comp_hub.active_color_table->rst.c_str());
                ++current_line;
            }
            else
            {
                dsp_io.write_text(dsp_comp_hub.active_color_table->rst.c_str());
                dsp_io.write_text("UNKN ");
                dsp_io.write_string_field(dsp_comp_hub.dsp_shared->monitor_con, dsp_comp_hub.term_cols - 34, false);
            }
        }
        else
        {
            dsp_io.write_text(dsp_comp_hub.active_color_table->warn.c_str());
            dsp_io.write_text("No selected connection");
            dsp_io.write_text(dsp_comp_hub.active_color_table->rst.c_str());
        }
    }
}

// Displays a progress bar
// The 'progress' argument is a percentage with two decimal places expressed as the percentage * 100,
// so, for example, 7035 is 70.35% progress.
// Accordingly, the minimum value is 0 and the maximum value is 10000.
void DisplayCommonImpl::display_progress_bar(
    const uint16_t  progress,
    const uint16_t  bar_length
) const
{
    const uint16_t safe_progress = std::min(progress, static_cast<uint16_t> (10000));
    const uint16_t finished_length = static_cast<uint16_t> (
        (static_cast<uint32_t> (bar_length) * safe_progress) / 10000
    );
    const uint16_t remaining_length = bar_length - finished_length;

    dsp_comp_hub.dsp_io->write_fill_seq(
        dsp_comp_hub.active_character_table->sync_blk_fin,
        finished_length
    );
    dsp_comp_hub.dsp_io->write_fill_seq(
        dsp_comp_hub.active_character_table->sync_blk_rmn,
        remaining_length
    );
}

void DisplayCommonImpl::page_navigation_cursor() const
{
    // Page navigation cursor
    dsp_io.cursor_xy(dsp_comp_hub.term_cols - DisplayConsts::PAGE_NAV_CURSOR_X, DisplayConsts::PAGE_NAV_Y);
    dsp_io.write_text(dsp_comp_hub.ansi_ctl->ANSI_CURSOR_ON.c_str());
}

void DisplayCommonImpl::display_problem_mode_label(const bool using_problem_mode) const
{
    dsp_io.cursor_xy(dsp_comp_hub.term_cols - DisplayConsts::PRB_MODE_X, DisplayConsts::PAGE_NAV_Y);
    if (problem_mode == problem_mode_type::AUTO)
    {
        if (using_problem_mode)
        {
            dsp_io.write_text(dsp_comp_hub.active_color_table->alert_label.c_str());
        }
        else
        {
            dsp_io.write_text(dsp_comp_hub.active_color_table->status_label.c_str());
        }
        dsp_io.write_text("Problems/Auto");
        dsp_io.write_text(dsp_comp_hub.active_color_table->rst.c_str());
    }
    else
    if (problem_mode == problem_mode_type::LOCK)
    {
        dsp_io.write_text(dsp_comp_hub.active_color_table->alert_label.c_str());
        dsp_io.write_text("Problems/Lock");
        dsp_io.write_text(dsp_comp_hub.active_color_table->rst.c_str());
    }
    else
    {
        dsp_io.write_text(dsp_comp_hub.active_color_table->rst.c_str());
        dsp_io.write_fill_char(' ', 13);
    }
}

void DisplayCommonImpl::display_selection_mode_label(const bool is_enabled) const
{
    dsp_io.cursor_xy(dsp_comp_hub.term_cols - DisplayConsts::SLCT_MODE_X, DisplayConsts::PAGE_NAV_Y);
    if (is_enabled)
    {
        dsp_io.write_text(dsp_comp_hub.active_color_table->status_label.c_str());
        dsp_io.write_text("Selection");
        dsp_io.write_text(dsp_comp_hub.active_color_table->rst.c_str());
    }
    else
    {
        dsp_io.write_text(dsp_comp_hub.active_color_table->rst.c_str());
        dsp_io.write_fill_char(' ', 9);
    }
}

uint32_t DisplayCommonImpl::calculate_page_count(const uint32_t lines, const uint32_t lines_per_page) const
{
    const uint32_t result_page_count =
        std::max(
            (lines / lines_per_page) + (lines % lines_per_page != 0 ? 1 : 0),
            static_cast<uint32_t> (1)
        );
    return result_page_count;
}

DisplayCommon::problem_mode_type DisplayCommonImpl::get_problem_mode() const noexcept
{
    return problem_mode;
}

void DisplayCommonImpl::toggle_problem_mode() noexcept
{
    switch (problem_mode)
    {
        case problem_mode_type::OFF:
            problem_mode = problem_mode_type::AUTO;
            break;
        case problem_mode_type::AUTO:
            problem_mode = problem_mode_type::LOCK;
            break;
        case problem_mode_type::LOCK:
            problem_mode = problem_mode_type::OFF;
            break;
        default:
            problem_mode = problem_mode_type::OFF;
            break;
    }
}

DisplayCommon::command_state_type DisplayCommonImpl::command_line_key_pressed(
    const uint32_t  key,
    ModularDisplay& display
) const
{
    DisplayCommon::command_state_type state = DisplayCommon::command_state_type::INPUT;
    if (key == KeyCodes::FUNC_12)
    {
        state = DisplayCommon::command_state_type::CANCEL;
        dsp_comp_hub.command_line->clear_text();
    }
    else
    if (key == KeyCodes::ENTER)
    {
        const bool processed = execute_command(display);
        state = processed ? DisplayCommon::command_state_type::CANCEL : DisplayCommon::command_state_type::INPUT;
    }
    else
    if (key == KeyCodes::TAB)
    {
        if (!command_completion())
        {
            argument_completion();
        }
        update_completion_hint();
    }
    else
    {
        // A space after the command word completes the command word, and moving the cursor right at the end
        // of the command line accepts the completion hint
        const bool completed =
            (key == static_cast<uint32_t> (' ') && command_completion()) ||
            ((key == KeyCodes::ARROW_RIGHT || key == KeyCodes::END) && accept_completion_hint());
        if (!completed)
        {
            dsp_comp_hub.command_line->key_pressed(key);
        }
        if (dsp_comp_hub.command_line->is_empty())
        {
            state = DisplayCommon::command_state_type::CANCEL;
            dsp_comp_hub.command_line->clear_text();
        }
        else
        {
            update_completion_hint();
        }
    }
    return state;
}

// Appends the completion hint to the command line if the cursor is at the end of the command line.
// Returns true if the completion hint was accepted.
bool DisplayCommonImpl::accept_completion_hint() const
{
    InputField& command_line = *(dsp_comp_hub.command_line);
    const std::string& hint = command_line.get_completion_hint();
    const bool accepted = !hint.empty() && command_line.get_cursor_position() == command_line.get_text().length();
    if (accepted)
    {
        command_line.set_text(command_line.get_text() + hint);
        command_line.display();
        command_line.cursor();
    }
    return accepted;
}

// Displays the rest of the command after the cursor if the command word, which the cursor is at the end of,
// can only be completed to a single command
void DisplayCommonImpl::update_completion_hint() const
{
    std::string hint;
    size_t word_start = 0;
    size_t word_end = 0;
    bool drbd_scope = false;
    const std::string& command = dsp_comp_hub.command_line->get_text();
    if (get_command_word(word_start, word_end, drbd_scope) && word_end == command.length() &&
        dsp_comp_hub.command_line->get_cursor_position() == word_end)
    {
        const std::string word = command.substr(word_start, word_end - word_start);
        std::string completion;
        if (complete_command_word(word, drbd_scope, completion) && completion.length() > word.length())
        {
            match_case(word, completion);
            hint = completion.substr(word.length());
        }
    }
    else
    if (dsp_comp_hub.command_line->get_cursor_position() == command.length())
    {
        // Completion of the argument
        std::string argument;
        const CommandInfo* const info = get_typed_argument(argument);
        CommandArguments::candidates_type candidates;
        if (info != nullptr && cmd_args.get_candidates(info->argument, argument, candidates))
        {
            const std::string part = argument.substr(candidates.part_start);
            std::string completion;
            if (complete_argument_part(candidates, part, completion) && completion.length() > part.length())
            {
                hint = completion.substr(part.length());
            }
        }
    }
    if (hint != dsp_comp_hub.command_line->get_completion_hint())
    {
        dsp_comp_hub.command_line->set_completion_hint(hint);
        dsp_comp_hub.command_line->display();
        dsp_comp_hub.command_line->cursor();
    }
}

// Finds the command word, the first word after the leading slash, or after two slashes, which limit the
// command to DRBD commands. Returns false if the command line does not start with a slash.
bool DisplayCommonImpl::get_command_word(size_t& word_start, size_t& word_end, bool& drbd_scope) const
{
    const std::string& command = dsp_comp_hub.command_line->get_text();
    const bool have_word = command.length() >= 1 && command[0] == '/';
    if (have_word)
    {
        drbd_scope = command.length() >= 2 && command[1] == '/';
        word_start = drbd_scope ? 2 : 1;
        word_end = command.find(' ', word_start);
        if (word_end == std::string::npos)
        {
            word_end = command.length();
        }
    }
    return have_word;
}

// Collects the commands that start with the specified word. With a single slash, both DRBDmon commands
// and DRBD commands can be entered.
void DisplayCommonImpl::get_matching_commands(
    const std::string&                  word,
    const bool                          drbd_scope,
    std::vector<const CommandInfo*>&    matches
) const
{
    const std::string word_upper = string_transformations::uppercase_copy_of(word);
    if (!drbd_scope)
    {
        dsp_comp_hub.global_cmd_exec->get_matching_commands(word_upper, matches);
    }
    dsp_comp_hub.drbd_cmd_exec->get_matching_commands(word_upper, matches);
}

// Sets completion to the upper-case name of the command that the word completes to, or else to the longest
// common prefix of all commands that start with the word, or to an empty string if no command starts with
// the word. Returns true if the word completes to a single command.
bool DisplayCommonImpl::complete_command_word(
    const std::string&  word,
    const bool          drbd_scope,
    std::string&        completion
) const
{
    bool unique = false;
    completion.clear();
    const std::string word_upper = string_transformations::uppercase_copy_of(word);
    if (!drbd_scope && word_upper == "D")
    {
        // Always completes to /display for convenience
        completion = cmd_names::KEY_CMD_DISPLAY;
        unique = true;
    }
    else
    if (!word.empty())
    {
        std::vector<const CommandInfo*> matches;
        get_matching_commands(word, drbd_scope, matches);
        for (const CommandInfo* const match : matches)
        {
            if (*(match->name) == word_upper)
            {
                // The word is a complete command, even if it is also the prefix of other commands
                completion = word_upper;
                unique = true;
                break;
            }
            if (completion.empty())
            {
                completion = *(match->name);
            }
            else
            {
                size_t common_length = word_upper.length();
                while (common_length < completion.length() && common_length < match->name->length() &&
                       completion[common_length] == (*(match->name))[common_length])
                {
                    ++common_length;
                }
                completion.erase(common_length);
            }
        }
        if (!unique)
        {
            unique = matches.size() == 1;
        }
    }
    return unique;
}

// Commands are completed in upper case only if the word contains upper case letters
void DisplayCommonImpl::match_case(const std::string& word, std::string& completion)
{
    const bool upper_case = std::any_of(
        word.begin(), word.end(),
        [](const char word_char) { return word_char >= 'A' && word_char <= 'Z'; }
    );
    if (!upper_case)
    {
        for (char& completion_char : completion)
        {
            if (completion_char >= 'A' && completion_char <= 'Z')
            {
                completion_char = static_cast<char> (completion_char - 'A' + 'a');
            }
        }
    }
}

// Completes the command word if the cursor is at its end. If the word completes to a single command,
// the cursor is placed after the space that follows the command.
// Returns true if the command word was completed.
bool DisplayCommonImpl::command_completion() const
{
    bool completed = false;
    size_t word_start = 0;
    size_t word_end = 0;
    bool drbd_scope = false;
    if (get_command_word(word_start, word_end, drbd_scope) &&
        dsp_comp_hub.command_line->get_cursor_position() == word_end)
    {
        std::string command = dsp_comp_hub.command_line->get_text();
        const std::string word = command.substr(word_start, word_end - word_start);
        std::string completion;
        const bool unique = complete_command_word(word, drbd_scope, completion);
        if (!completion.empty())
        {
            match_case(word, completion);
            command.replace(word_start, word_end - word_start, completion);
            size_t cursor_pos = word_start + completion.length();
            if (unique)
            {
                if (cursor_pos >= command.length() || command[cursor_pos] != ' ')
                {
                    command.insert(cursor_pos, 1, ' ');
                }
                ++cursor_pos;
            }
            dsp_comp_hub.command_line->set_text(command);
            dsp_comp_hub.command_line->set_cursor_position(cursor_pos);
            dsp_comp_hub.command_line->display();
            dsp_comp_hub.command_line->cursor();
            completed = true;
        }
    }
    return completed;
}

void DisplayCommonImpl::activate_command_line() const
{
    const std::string& command = dsp_comp_hub.command_line->get_text();
    if (command.length() == 0)
    {
        dsp_comp_hub.command_line->set_text("/");
    }
}

// Finds the command whose argument is typed, and the argument as far as it is typed. Returns nullptr unless the
// command line consists of a known command, followed by a space and at most one argument.
const CommandInfo* DisplayCommonImpl::get_typed_argument(std::string& argument) const
{
    const CommandInfo* info = nullptr;
    size_t word_start = 0;
    size_t word_end = 0;
    bool drbd_scope = false;
    const std::string& command = dsp_comp_hub.command_line->get_text();
    if (get_command_word(word_start, word_end, drbd_scope) && word_end < command.length())
    {
        size_t arg_start = command.find_first_not_of(' ', word_end);
        if (arg_start == std::string::npos)
        {
            arg_start = command.length();
        }
        if (command.find(' ', arg_start) == std::string::npos)
        {
            argument = command.substr(arg_start);
            const std::string word = command.substr(word_start, word_end - word_start);
            const std::string word_upper = string_transformations::uppercase_copy_of(word);
            std::vector<const CommandInfo*> matches;
            get_matching_commands(word, drbd_scope, matches);
            for (const CommandInfo* const match : matches)
            {
                if (*(match->name) == word_upper)
                {
                    info = match;
                    break;
                }
            }
        }
    }
    return info;
}

// Sets completion to the candidate that the typed part of the argument completes to, or else to the longest common
// prefix of the candidates. Returns true if the part completes to a single candidate.
bool DisplayCommonImpl::complete_argument_part(
    const CommandArguments::candidates_type&    candidates,
    const std::string&                          part,
    std::string&                                completion
) const
{
    completion.clear();
    bool first = true;
    for (const std::string& name : candidates.names)
    {
        if (first)
        {
            completion = name;
            first = false;
        }
        else
        {
            size_t common_length = part.length();
            while (common_length < completion.length() && common_length < name.length() &&
                   completion[common_length] == name[common_length])
            {
                ++common_length;
            }
            completion.erase(common_length);
        }
    }
    if (candidates.keywords)
    {
        match_case(part, completion);
    }
    else
    if (first)
    {
        completion = part;
    }
    return candidates.names.size() == 1;
}

// Completes the argument if the cursor is at the end of the command line. If the argument completes to a single
// candidate and another part of the argument must follow, the separator of the next part is appended.
// Returns true if the argument was completed.
bool DisplayCommonImpl::argument_completion() const
{
    bool completed = false;
    std::string argument;
    const CommandInfo* const info = get_typed_argument(argument);
    CommandArguments::candidates_type candidates;
    if (info != nullptr &&
        dsp_comp_hub.command_line->get_cursor_position() == dsp_comp_hub.command_line->get_text().length() &&
        cmd_args.get_candidates(info->argument, argument, candidates) && !candidates.names.empty())
    {
        const std::string part = argument.substr(candidates.part_start);
        std::string completion;
        if (complete_argument_part(candidates, part, completion) && candidates.separator != '\0')
        {
            completion.push_back(candidates.separator);
        }
        if (completion != part)
        {
            replace_argument_part(completion);
            completed = true;
        }
    }
    return completed;
}

// Replaces the part of the argument that is completed with the specified completion
void DisplayCommonImpl::replace_argument_part(const std::string& completion) const
{
    std::string argument;
    const CommandInfo* const info = get_typed_argument(argument);
    CommandArguments::candidates_type candidates;
    if (info != nullptr && cmd_args.get_candidates(info->argument, argument, candidates))
    {
        std::string command = dsp_comp_hub.command_line->get_text();
        const size_t part_length = argument.length() - candidates.part_start;
        command.replace(command.length() - part_length, part_length, completion);
        dsp_comp_hub.command_line->set_text(command);
        dsp_comp_hub.command_line->display();
        dsp_comp_hub.command_line->cursor();
    }
}

// Lists the commands that start with the command word in a pane at the bottom of the screen. Once the command word
// is followed by a space, only the command is listed, with the syntax of its arguments. Commands are listed with
// their syntax and description if they fit into the pane, otherwise only their names are listed, in columns.
void DisplayCommonImpl::display_command_pane() const
{
    cmd_pane_y = 0;
    cmd_pane_areas.clear();

    size_t word_start = 0;
    size_t word_end = 0;
    bool drbd_scope = false;
    if (get_command_word(word_start, word_end, drbd_scope))
    {
        const std::string& command = dsp_comp_hub.command_line->get_text();
        const std::string word = command.substr(word_start, word_end - word_start);
        const std::string word_upper = string_transformations::uppercase_copy_of(word);
        const std::string slashes(drbd_scope ? "//" : "/");

        std::vector<const CommandInfo*> global_commands;
        std::vector<const CommandInfo*> drbd_commands;
        if (!drbd_scope)
        {
            dsp_comp_hub.global_cmd_exec->get_matching_commands(word_upper, global_commands);
        }
        dsp_comp_hub.drbd_cmd_exec->get_matching_commands(word_upper, drbd_commands);

        // After the command word, only the command itself is listed
        const bool word_complete = word_end < command.length();
        if (word_complete)
        {
            const auto not_command = [&word_upper](const CommandInfo* const info) { return *(info->name) != word_upper; };
            global_commands.erase(
                std::remove_if(global_commands.begin(), global_commands.end(), not_command), global_commands.end()
            );
            drbd_commands.erase(
                std::remove_if(drbd_commands.begin(), drbd_commands.end(), not_command), drbd_commands.end()
            );
        }

        // Group headings are only displayed if there are commands in both groups
        const bool both_groups = !global_commands.empty() && !drbd_commands.empty();
        const size_t heading_rows = both_groups ? 2 : 0;
        const size_t command_count = global_commands.size() + drbd_commands.size();

        uint16_t name_width = 0;
        uint16_t syntax_width = 0;
        for (const std::vector<const CommandInfo*>* const group : {&global_commands, &drbd_commands})
        {
            for (const CommandInfo* const info : *group)
            {
                name_width = std::max(name_width, static_cast<uint16_t> (slashes.length() + info->name->length()));
                syntax_width = std::max(syntax_width, static_cast<uint16_t> (std::strlen(info->syntax)));
            }
        }

        const uint16_t max_text_rows = std::max(get_max_pane_rows(), static_cast<uint16_t> (2)) - 1;
        const bool detailed = command_count + heading_rows <= max_text_rows;
        uint16_t columns = 1;
        size_t text_rows = 1;
        if (command_count == 0)
        {
            text_rows = 1;
        }
        else
        if (detailed)
        {
            text_rows = command_count + heading_rows;
        }
        else
        {
            const uint16_t column_width = name_width + 2;
            columns = std::max(static_cast<uint16_t> ((dsp_comp_hub.term_cols - 1) / column_width),
                               static_cast<uint16_t> (1));
            text_rows = heading_rows +
                (global_commands.size() + columns - 1) / columns + (drbd_commands.size() + columns - 1) / columns;
        }

        // Once the command is followed by a space, the candidates for its argument are listed below the command
        std::string argument;
        CommandArguments::candidates_type arg_candidates;
        const CommandInfo* const arg_info = word_complete && command_count == 1 ? get_typed_argument(argument) : nullptr;
        const bool list_arguments = arg_info != nullptr &&
            cmd_args.get_candidates(arg_info->argument, argument, arg_candidates);
        uint16_t arg_width = 0;
        uint16_t arg_columns = 1;
        if (list_arguments)
        {
            for (const std::string& name : arg_candidates.names)
            {
                arg_width = std::max(arg_width, static_cast<uint16_t> (std::min(name.length(), size_t(80))));
            }
            arg_columns = std::max(static_cast<uint16_t> ((dsp_comp_hub.term_cols - 1) / (arg_width + 2)),
                                   static_cast<uint16_t> (1));
            const size_t arg_rows = arg_candidates.names.empty() ?
                1 : (arg_candidates.names.size() + arg_columns - 1) / arg_columns;
            text_rows += 1 + arg_rows;
        }

        const bool truncated = text_rows > max_text_rows;
        const uint16_t pane_rows = static_cast<uint16_t> (std::min(text_rows, static_cast<size_t> (max_text_rows)) + 1);

        cmd_pane_y = display_pane(pane_rows, " Commands ", 3, false, truncated);
        const uint16_t end_y = cmd_pane_y + pane_rows;
        uint16_t current_y = cmd_pane_y + 1;

        const ColorTable& clr = *(dsp_comp_hub.active_color_table);
        if (command_count == 0)
        {
            dsp_io.cursor_xy(2, current_y);
            dsp_io.write_text(clr.help_text.c_str());
            dsp_io.write_text(word_complete ? "Unknown command " : "No command starts with ");
            dsp_io.write_text(clr.emp_clm_text[3].c_str());
            std::string unknown_cmd = slashes + word;
            if (unknown_cmd.length() > dsp_comp_hub.term_cols - 30U)
            {
                unknown_cmd.erase(dsp_comp_hub.term_cols - 30U);
            }
            dsp_io.write_text(unknown_cmd.c_str());
            dsp_io.write_text(clr.rst.c_str());
        }
        else
        {
            display_command_group(
                global_commands, both_groups ? "DRBDmon commands" : nullptr, word, slashes,
                detailed, name_width, syntax_width, columns, end_y, current_y
            );
            display_command_group(
                drbd_commands, both_groups ? "DRBD commands" : nullptr, word, slashes,
                detailed, name_width, syntax_width, columns, end_y, current_y
            );
            if (list_arguments)
            {
                display_argument_candidates(
                    arg_candidates, argument.substr(arg_candidates.part_start), arg_width, arg_columns, end_y, current_y
                );
            }
        }

        // The hotkey bar of the display is replaced by the hotkeys of the command line
        dsp_io.cursor_xy(1, dsp_comp_hub.term_rows);
        dsp_io.write_text(clr.rst.c_str());
        dsp_io.write_fill_char(' ', dsp_comp_hub.term_cols - 1);
        const std::vector<hotkey_entry> entries =
        {
            {" TAB ", " Complete ", KeyCodes::TAB},
            {" ENTER ", " Execute ", KeyCodes::ENTER},
            {" F12 ", " Cancel ", KeyCodes::FUNC_12}
        };
        display_hotkeys(entries);

        dsp_comp_hub.command_line->cursor();
    }
}

void DisplayCommonImpl::display_command_group(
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
) const
{
    const ColorTable& clr = *(dsp_comp_hub.active_color_table);
    if (!commands.empty() && heading != nullptr && current_y < end_y)
    {
        dsp_io.cursor_xy(2, current_y);
        dsp_io.write_text(clr.emp_clm_text[0].c_str());
        dsp_io.write_text(heading);
        dsp_io.write_text(clr.rst.c_str());
        ++current_y;
    }

    const size_t count = commands.size();
    const uint16_t column_width = name_width + 2;
    // In columns, the commands are ordered from top to bottom, then from left to right
    const size_t group_rows = detailed ? count : (count + columns - 1) / columns;
    for (size_t row_idx = 0; row_idx < group_rows && current_y < end_y; ++row_idx)
    {
        for (size_t idx = row_idx; idx < count; idx += group_rows)
        {
            const CommandInfo* const info = commands[idx];
            const uint16_t column = static_cast<uint16_t> (2 + ((idx - row_idx) / group_rows) * column_width);

            std::string name = *(info->name);
            match_case(word, name);
            dsp_io.cursor_xy(column, current_y);
            dsp_io.write_text(clr.emp_clm_text[3].c_str());
            dsp_io.write_text(slashes.c_str());
            // The part of the command that was typed is highlighted
            const size_t match_length = std::min(word.length(), name.length());
            if (match_length >= 1)
            {
                dsp_io.write_text(clr.menu_key_match.c_str());
                dsp_io.write_text(name.substr(0, match_length).c_str());
                dsp_io.write_text(clr.rst.c_str());
                dsp_io.write_text(clr.emp_clm_text[3].c_str());
            }
            dsp_io.write_text(name.substr(match_length).c_str());
            cmd_pane_areas.push_back(
                command_area{
                    current_y, column, static_cast<uint16_t> (slashes.length() + name.length()), info, std::string()
                }
            );

            if (detailed)
            {
                // Syntax and description, in columns, as far as they fit into the line
                std::string line(name_width - slashes.length() - name.length() + 2, ' ');
                line.append(info->syntax);
                const size_t syntax_column_width = syntax_width >= 1 ? syntax_width + 2 : 0;
                line.append(name_width + 2 + syntax_column_width - slashes.length() - name.length() - line.length(), ' ');
                line.append(info->description);
                const size_t max_length = dsp_comp_hub.term_cols > column + slashes.length() + name.length() ?
                    dsp_comp_hub.term_cols - column - slashes.length() - name.length() : 0;
                if (line.length() > max_length)
                {
                    line.erase(max_length >= 6 ? max_length - 3 : max_length);
                    if (max_length >= 6)
                    {
                        line.append("...");
                    }
                }
                dsp_io.write_text(clr.help_text.c_str());
                dsp_io.write_text(line.c_str());
            }
            dsp_io.write_text(clr.rst.c_str());
            if (detailed)
            {
                break;
            }
        }
        ++current_y;
    }
}

void DisplayCommonImpl::display_argument_candidates(
    const CommandArguments::candidates_type&    candidates,
    const std::string&                          part,
    const uint16_t                              name_width,
    const uint16_t                              columns,
    const uint16_t                              end_y,
    uint16_t&                                   current_y
) const
{
    const ColorTable& clr = *(dsp_comp_hub.active_color_table);
    if (current_y < end_y)
    {
        dsp_io.cursor_xy(2, current_y);
        dsp_io.write_text(clr.emp_clm_text[0].c_str());
        std::string heading = candidates.heading;
        if (heading.length() > dsp_comp_hub.term_cols - 2U)
        {
            heading.erase(dsp_comp_hub.term_cols - 2U);
        }
        dsp_io.write_text(heading.c_str());
        dsp_io.write_text(clr.rst.c_str());
        ++current_y;
    }

    const size_t count = candidates.names.size();
    if (count == 0 && current_y < end_y)
    {
        dsp_io.cursor_xy(2, current_y);
        dsp_io.write_text(clr.help_text.c_str());
        dsp_io.write_text(part.empty() ? "None" : "None starts with the typed text");
        dsp_io.write_text(clr.rst.c_str());
        ++current_y;
    }

    // Ordered from top to bottom, then from left to right
    const size_t rows = (count + columns - 1) / columns;
    for (size_t row_idx = 0; row_idx < rows && current_y < end_y; ++row_idx)
    {
        for (size_t idx = row_idx; idx < count; idx += rows)
        {
            const uint16_t column = static_cast<uint16_t> (2 + ((idx - row_idx) / rows) * (name_width + 2));
            std::string name = candidates.names[idx];
            if (candidates.keywords)
            {
                match_case(part, name);
            }
            if (name.length() > name_width)
            {
                name.erase(name_width);
            }

            dsp_io.cursor_xy(column, current_y);
            // The part of the candidate that was typed is highlighted
            const size_t match_length = std::min(part.length(), name.length());
            if (match_length >= 1)
            {
                dsp_io.write_text(clr.menu_key_match.c_str());
                dsp_io.write_text(name.substr(0, match_length).c_str());
                dsp_io.write_text(clr.rst.c_str());
            }
            dsp_io.write_text(clr.help_text.c_str());
            dsp_io.write_text(name.substr(match_length).c_str());
            dsp_io.write_text(clr.rst.c_str());

            std::string completion = candidates.names[idx];
            if (candidates.keywords)
            {
                match_case(part, completion);
            }
            if (candidates.separator != '\0')
            {
                completion.push_back(candidates.separator);
            }
            cmd_pane_areas.push_back(
                command_area{current_y, column, static_cast<uint16_t> (name.length()), nullptr, completion}
            );
        }
        ++current_y;
    }
}

bool DisplayCommonImpl::command_pane_mouse_action(MouseEvent& mouse) const
{
    const bool in_pane = cmd_pane_y != 0 && mouse.coord_row >= cmd_pane_y &&
                         mouse.coord_row < dsp_comp_hub.term_rows - DisplayConsts::CMD_LINE_Y;
    if (in_pane && mouse.button == MouseEvent::button_id::BUTTON_01 &&
        mouse.event == MouseEvent::event_id::MOUSE_RELEASE)
    {
        // Clicking a command puts it on the command line, ready for its arguments
        for (const command_area& area : cmd_pane_areas)
        {
            if (mouse.coord_row == area.row && mouse.coord_column >= area.column &&
                mouse.coord_column < area.column + area.width && area.command == nullptr)
            {
                // Clicking a candidate for the argument completes the argument
                replace_argument_part(area.argument);
                update_completion_hint();
                dsp_comp_hub.dsp_selector->refresh_display();
                break;
            }
            else
            if (mouse.coord_row == area.row && mouse.coord_column >= area.column &&
                mouse.coord_column < area.column + area.width)
            {
                size_t word_start = 0;
                size_t word_end = 0;
                bool drbd_scope = false;
                get_command_word(word_start, word_end, drbd_scope);
                const std::string& command = dsp_comp_hub.command_line->get_text();
                const std::string word = command.substr(word_start, word_end - word_start);
                std::string name = *(area.command->name);
                match_case(word, name);
                std::string updated_command(drbd_scope ? "//" : "/");
                updated_command.append(name);
                updated_command.append(" ");
                dsp_comp_hub.command_line->set_text(updated_command);
                update_completion_hint();
                dsp_comp_hub.dsp_selector->refresh_display();
                break;
            }
        }
    }
    return in_pane;
}

bool DisplayCommonImpl::execute_command(ModularDisplay& display) const
{
    bool processed = false;
    const std::string& command = dsp_comp_hub.command_line->get_text();
    // All commands start with '/'
    if (command.length() >= 2)
    {
        StringTokenizer tokenizer(command, DisplayConsts::CMD_TOKEN_DELIMITER);
        if (tokenizer.has_next())
        {
            std::string keyword = tokenizer.next();
            if (keyword.length() >= 2)
            {
                keyword.erase(0, 1);
                std::string upper_keyword = string_transformations::uppercase_copy_of(keyword);
                if (upper_keyword.find("/") == 0)
                {
                    upper_keyword.erase(0, 1);
                    processed = dsp_comp_hub.drbd_cmd_exec->execute_command(upper_keyword, tokenizer);
                }
                else
                {
                    processed = dsp_comp_hub.global_cmd_exec->execute_command(upper_keyword, tokenizer);
                    if (!processed)
                    {
                        processed = display.execute_command(upper_keyword, tokenizer);
                        if (!processed)
                        {
                            processed = dsp_comp_hub.drbd_cmd_exec->execute_command(upper_keyword, tokenizer);
                        }
                    }
                }
            }
        }
    }
    if (processed)
    {
        dsp_comp_hub.command_line->clear_text();
    }
    return processed;
}

void DisplayCommonImpl::application_idle() const
{
    display_working_indicator(false);
}

void DisplayCommonImpl::application_working() const
{
    dsp_io.write_text(dsp_comp_hub.ansi_ctl->ANSI_CURSOR_OFF.c_str());
    display_working_indicator(true);
    // The indicator must become visible before the long running operation starts
    dsp_io.flush();
}

// Displays the application working indicator at the end of the command line, in the colors of the command line's
// input field. The separator symbol between the input field and the indicator is displayed in both states, so that
// the indicator does not appear to be a part of the command.
void DisplayCommonImpl::display_working_indicator(const bool working) const
{
    const ColorTable& clr = *(dsp_comp_hub.active_color_table);
    const CharacterTable& chr = *(dsp_comp_hub.active_character_table);
    const uint16_t separator_x = static_cast<uint16_t> (dsp_comp_hub.term_cols - DisplayConsts::HOURGLASS_X - 1);
    const uint16_t cmd_line_y = static_cast<uint16_t> (dsp_comp_hub.term_rows - DisplayConsts::CMD_LINE_Y);

    dsp_io.cursor_xy(separator_x, cmd_line_y);
    dsp_io.write_text(clr.cmd_input.c_str());
    dsp_io.write_text(chr.sym_working_separator.c_str());
    // Up to the last column, which the indicator reaches if its symbol is a double width character
    dsp_io.write_fill_char(' ', DisplayConsts::HOURGLASS_X + 1);
    if (working)
    {
        dsp_io.cursor_xy(separator_x + 2, cmd_line_y);
        dsp_io.write_text(chr.sym_working.c_str());
        dsp_io.write_text(" Working");
    }
    dsp_io.write_text(clr.rst.c_str());
}

void DisplayCommonImpl::write_hotkey(const ColorTable& clr, const char* const key, const char* const label) const
{
    dsp_io.write_text(clr.hotkey_field.c_str());
    dsp_io.write_text(key);
    dsp_io.write_text(clr.hotkey_label.c_str());
    dsp_io.write_text(label);
}

void DisplayCommonImpl::hotkey_spacer() const
{
    dsp_io.write_fill_char(' ', HOTKEY_SPACER_WIDTH);
}
