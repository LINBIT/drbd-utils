#ifndef COMMANDARGUMENTS_H
#define COMMANDARGUMENTS_H

#include <default_types.h>
#include <terminal/ComponentsHub.h>
#include <terminal/CommandInfo.h>
#include <objects/VolumesContainer.h>
#include <string>
#include <vector>

// Collects the possible completions of the argument of a command
class CommandArguments
{
  public:
    struct candidates_type
    {
        // Offset of the part of the argument that is completed. Arguments of DRBD commands consist of several
        // parts, like resource:connection/volume, and only the last part is completed.
        size_t                      part_start  {0};
        // Heading of the list of candidates, e.g. "Connections of tst00"
        std::string                 heading;
        // The candidates that start with the part of the argument that is typed, in the order in which they
        // are listed
        std::vector<std::string>    names;
        // Keywords are compared case-insensitively, names of DRBD objects case-sensitively
        bool                        keywords    {false};
        // Appended after a unique completion if another part of the argument must follow, otherwise 0
        char                        separator   {'\0'};
    };

    explicit CommandArguments(const ComponentsHub& comp_hub);
    virtual ~CommandArguments() noexcept;

    // Collects the candidates for the specified argument, which is typed so far, of a command that takes
    // an argument of the specified type. Returns false if the argument cannot be completed.
    virtual bool get_candidates(
        const CommandInfo::argument_type    type,
        const std::string&                  argument,
        candidates_type&                    candidates
    ) const;

  private:
    const ComponentsHub& dsp_comp_hub;

    void add_resource_names(std::vector<std::string>& names) const;
    void add_connection_names(const std::string& rsc_name, std::vector<std::string>& names) const;
    void add_volume_numbers(const std::string& rsc_name, std::vector<std::string>& names) const;
    void add_peer_volume_numbers(
        const std::string&          rsc_name,
        const std::string&          con_name,
        std::vector<std::string>&   names
    ) const;
    void add_minor_numbers(std::vector<std::string>& names) const;
    static void add_volumes_of(VolumesContainer& container, std::vector<std::string>& names);
    static void sort_numerically(std::vector<std::string>& names);
};

#endif /* COMMANDARGUMENTS_H */
