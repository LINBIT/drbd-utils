#ifndef GLOBALCOMMANDS_H
#define GLOBALCOMMANDS_H

#include <default_types.h>
#include <StringTokenizer.h>
#include <string>
#include <vector>
#include <terminal/CommandInfo.h>

class GlobalCommands
{
  public:
    virtual ~GlobalCommands() noexcept
    {
    }

    virtual bool execute_command(const std::string& command, StringTokenizer& tokenizer) = 0;
    // Appends the commands that start with the specified upper-case prefix, in alphabetical order
    virtual void get_matching_commands(const std::string& prefix, std::vector<const CommandInfo*>& matches) = 0;
};

#endif /* GLOBALCOMMANDS_H */
