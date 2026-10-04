#include <terminal/CommandArguments.h>
#include <terminal/DisplaySelector.h>
#include <terminal/DisplayId.h>
#include <terminal/SharedData.h>
#include <objects/DrbdResource.h>
#include <objects/DrbdConnection.h>
#include <objects/DrbdVolume.h>
#include <string_transformations.h>
#include <algorithm>
#include <cstdlib>

CommandArguments::CommandArguments(const ComponentsHub& comp_hub):
    dsp_comp_hub(comp_hub)
{
}

CommandArguments::~CommandArguments() noexcept
{
}

bool CommandArguments::get_candidates(
    const CommandInfo::argument_type    type,
    const std::string&                  argument,
    candidates_type&                    candidates
) const
{
    candidates.part_start = 0;
    candidates.heading.clear();
    candidates.names.clear();
    candidates.keywords = false;
    candidates.separator = '\0';

    const std::string& monitor_rsc = dsp_comp_hub.dsp_shared->monitor_rsc;
    const std::string& monitor_con = dsp_comp_hub.dsp_shared->monitor_con;
    const DisplayId::display_page active_page = dsp_comp_hub.dsp_selector->get_active_page();
    const bool peer_volumes =
        active_page == DisplayId::display_page::PEER_VLM_LIST ||
        active_page == DisplayId::display_page::PEER_VLM_DETAIL ||
        active_page == DisplayId::display_page::PEER_VLM_ACTIONS;

    // Connections and volumes can only be completed if the display shows a resource
    const bool rsc_dependent =
        type == CommandInfo::argument_type::CONNECTION ||
        type == CommandInfo::argument_type::VOLUME ||
        (type == CommandInfo::argument_type::LIST_ITEM && active_page != DisplayId::display_page::RSC_LIST);
    bool completable = !(rsc_dependent && monitor_rsc.empty());
    std::vector<std::string> names;
    switch (completable ? type : CommandInfo::argument_type::NONE)
    {
        case CommandInfo::argument_type::DISPLAY:
            candidates.heading = "Displays";
            candidates.keywords = true;
            dsp_comp_hub.dsp_selector->get_display_names(names);
            break;
        case CommandInfo::argument_type::PAGE:
            candidates.heading = "Page number or keyword";
            candidates.keywords = true;
            names.push_back("LAST");
            break;
        case CommandInfo::argument_type::COLOR_SCHEME:
            candidates.heading = "Color schemes";
            candidates.keywords = true;
            names = {"DARK256", "DARK16", "LIGHT256", "LIGHT16", "DEFAULT"};
            break;
        case CommandInfo::argument_type::CHARACTER_SET:
            candidates.heading = "Character sets";
            candidates.keywords = true;
            names = {"UNICODE", "UTF-8", "ASCII", "DEFAULT"};
            break;
        case CommandInfo::argument_type::RESOURCE:
            candidates.heading = "Resources";
            add_resource_names(names);
            break;
        case CommandInfo::argument_type::CONNECTION:
            candidates.heading = "Connections of " + monitor_rsc;
            add_connection_names(monitor_rsc, names);
            break;
        case CommandInfo::argument_type::VOLUME:
            if (peer_volumes)
            {
                candidates.heading = "Peer volumes of " + monitor_rsc + ":" + monitor_con;
                add_peer_volume_numbers(monitor_rsc, monitor_con, names);
            }
            else
            {
                candidates.heading = "Volumes of " + monitor_rsc;
                add_volume_numbers(monitor_rsc, names);
            }
            break;
        case CommandInfo::argument_type::MINOR_NR:
            candidates.heading = "Minor numbers";
            add_minor_numbers(names);
            break;
        case CommandInfo::argument_type::LIST_ITEM:
            // The items of the list that the display shows
            if (active_page == DisplayId::display_page::RSC_LIST)
            {
                candidates.heading = "Resources";
                add_resource_names(names);
            }
            else
            if (active_page == DisplayId::display_page::CON_LIST)
            {
                candidates.heading = "Connections of " + monitor_rsc;
                add_connection_names(monitor_rsc, names);
            }
            else
            if (active_page == DisplayId::display_page::VLM_LIST)
            {
                candidates.heading = "Volumes of " + monitor_rsc;
                add_volume_numbers(monitor_rsc, names);
            }
            else
            if (active_page == DisplayId::display_page::PEER_VLM_LIST)
            {
                candidates.heading = "Peer volumes of " + monitor_rsc + ":" + monitor_con;
                add_peer_volume_numbers(monitor_rsc, monitor_con, names);
            }
            else
            {
                completable = false;
            }
            break;
        case CommandInfo::argument_type::DRBD_RESOURCE:
            // fall-through
        case CommandInfo::argument_type::DRBD_CONNECTION:
            // fall-through
        case CommandInfo::argument_type::DRBD_VOLUME:
            // fall-through
        case CommandInfo::argument_type::DRBD_PEER_VOLUME:
        {
            // resource, resource:connection, resource/volume or resource:connection/volume
            const bool with_con =
                type == CommandInfo::argument_type::DRBD_CONNECTION ||
                type == CommandInfo::argument_type::DRBD_PEER_VOLUME;
            const bool with_vlm =
                type == CommandInfo::argument_type::DRBD_VOLUME ||
                type == CommandInfo::argument_type::DRBD_PEER_VOLUME;
            const size_t con_idx = argument.find(':');
            const size_t vlm_idx = argument.find('/');
            if (con_idx == std::string::npos && vlm_idx == std::string::npos)
            {
                candidates.heading = "Resources";
                add_resource_names(names);
                if (type == CommandInfo::argument_type::DRBD_VOLUME)
                {
                    candidates.separator = '/';
                }
                else
                if (type == CommandInfo::argument_type::DRBD_PEER_VOLUME)
                {
                    candidates.separator = ':';
                }
            }
            else
            if (with_con && con_idx != std::string::npos && vlm_idx == std::string::npos)
            {
                const std::string rsc_name = argument.substr(0, con_idx);
                candidates.part_start = con_idx + 1;
                candidates.heading = "Connections of " + rsc_name;
                add_connection_names(rsc_name, names);
                if (type == CommandInfo::argument_type::DRBD_PEER_VOLUME)
                {
                    candidates.separator = '/';
                }
            }
            else
            if (with_vlm && vlm_idx != std::string::npos && (con_idx == std::string::npos) != with_con &&
                (con_idx == std::string::npos || con_idx < vlm_idx))
            {
                const std::string rsc_name = argument.substr(0, with_con ? con_idx : vlm_idx);
                candidates.part_start = vlm_idx + 1;
                if (with_con)
                {
                    const std::string con_name = argument.substr(con_idx + 1, vlm_idx - con_idx - 1);
                    candidates.heading = "Peer volumes of " + rsc_name + ":" + con_name;
                    add_peer_volume_numbers(rsc_name, con_name, names);
                }
                else
                {
                    candidates.heading = "Volumes of " + rsc_name;
                    add_volume_numbers(rsc_name, names);
                }
            }
            else
            {
                completable = false;
            }
            break;
        }
        case CommandInfo::argument_type::NONE:
            // fall-through
        default:
            completable = false;
            break;
    }

    if (completable)
    {
        // Only the candidates that start with the part of the argument that is typed
        const std::string part = argument.substr(candidates.part_start);
        const std::string part_upper = string_transformations::uppercase_copy_of(part);
        for (const std::string& name : names)
        {
            const bool matches = candidates.keywords ?
                name.compare(0, part_upper.length(), part_upper) == 0 :
                name.compare(0, part.length(), part) == 0;
            if (matches)
            {
                candidates.names.push_back(name);
            }
        }
    }
    return completable;
}

void CommandArguments::add_resource_names(std::vector<std::string>& names) const
{
    ResourcesMap::KeysIterator rsc_iter(*(dsp_comp_hub.rsc_map));
    while (rsc_iter.has_next())
    {
        names.push_back(*(rsc_iter.next()));
    }
}

void CommandArguments::add_connection_names(const std::string& rsc_name, std::vector<std::string>& names) const
{
    DrbdResource* const rsc = dsp_comp_hub.rsc_map->get(&rsc_name);
    if (rsc != nullptr)
    {
        DrbdResource::ConnectionsIterator con_iter = rsc->connections_iterator();
        while (con_iter.has_next())
        {
            names.push_back(con_iter.next()->get_name());
        }
    }
}

void CommandArguments::add_volume_numbers(const std::string& rsc_name, std::vector<std::string>& names) const
{
    DrbdResource* const rsc = dsp_comp_hub.rsc_map->get(&rsc_name);
    if (rsc != nullptr)
    {
        add_volumes_of(*rsc, names);
    }
}

void CommandArguments::add_peer_volume_numbers(
    const std::string&          rsc_name,
    const std::string&          con_name,
    std::vector<std::string>&   names
) const
{
    DrbdResource* const rsc = dsp_comp_hub.rsc_map->get(&rsc_name);
    if (rsc != nullptr)
    {
        DrbdConnection* const con = rsc->get_connection(con_name);
        if (con != nullptr)
        {
            add_volumes_of(*con, names);
        }
    }
}

void CommandArguments::add_minor_numbers(std::vector<std::string>& names) const
{
    ResourcesMap::ValuesIterator rsc_iter(*(dsp_comp_hub.rsc_map));
    while (rsc_iter.has_next())
    {
        DrbdResource* const rsc = rsc_iter.next();
        VolumesContainer::VolumesIterator vlm_iter = rsc->volumes_iterator();
        while (vlm_iter.has_next())
        {
            const int32_t minor_nr = vlm_iter.next()->get_minor_nr();
            if (minor_nr >= 0)
            {
                names.push_back(std::to_string(minor_nr));
            }
        }
    }
    sort_numerically(names);
}

void CommandArguments::add_volumes_of(VolumesContainer& container, std::vector<std::string>& names)
{
    VolumesContainer::VolumesIterator vlm_iter = container.volumes_iterator();
    while (vlm_iter.has_next())
    {
        names.push_back(std::to_string(vlm_iter.next()->get_volume_nr()));
    }
    sort_numerically(names);
}

void CommandArguments::sort_numerically(std::vector<std::string>& names)
{
    std::sort(
        names.begin(), names.end(),
        [](const std::string& left, const std::string& right)
        {
            return left.length() != right.length() ? left.length() < right.length() : left < right;
        }
    );
}
