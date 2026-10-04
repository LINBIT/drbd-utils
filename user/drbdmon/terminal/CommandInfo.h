#ifndef COMMANDINFO_H
#define COMMANDINFO_H

#include <default_types.h>
#include <string>

// Describes a command of the command line, for command completion and the list of commands
class CommandInfo
{
  public:
    // Kind of the command's argument, for the completion of arguments
    enum class argument_type : uint8_t
    {
        NONE,
        // Display identifier
        DISPLAY,
        // Page number or the keyword LAST
        PAGE,
        COLOR_SCHEME,
        CHARACTER_SET,
        // Name of a resource
        RESOURCE,
        // Name of a connection of the resource that the display shows
        CONNECTION,
        // Number of a volume of the resource or connection that the display shows
        VOLUME,
        // Minor number of a volume of any resource
        MINOR_NR,
        // Item of the list that the display shows
        LIST_ITEM,
        // DRBD command objects: resource, resource:connection, resource/volume, resource:connection/volume
        DRBD_RESOURCE,
        DRBD_CONNECTION,
        DRBD_VOLUME,
        DRBD_PEER_VOLUME
    };

    CommandInfo(
        const std::string* const    name_ref,
        const char* const           syntax_ref,
        const char* const           description_ref,
        const argument_type         argument_ref
    ):
        name(name_ref),
        syntax(syntax_ref),
        description(description_ref),
        argument(argument_ref)
    {
    }

    virtual ~CommandInfo() noexcept
    {
    }

    // Upper-case name of the command
    const std::string*  name        {nullptr};
    // Arguments of the command, empty if the command has no arguments
    const char*         syntax      {nullptr};
    // Short description of the command, fits a single line
    const char*         description {nullptr};
    argument_type       argument    {argument_type::NONE};
};

#endif /* COMMANDINFO_H */
