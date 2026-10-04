#ifndef COMMANDSBASE_H_
#define COMMANDSBASE_H_

#include <default_types.h>
#include <string>
#include <new>
#include <memory>
#include <QTree.h>
#include <StringTokenizer.h>
#include <comparators.h>
#include <string_transformations.h>
#include <terminal/CommandInfo.h>
#include <vector>

template<class T>
class CommandsBase
{
  protected:
    typedef bool (T::*cmd_func_type)(const std::string& command, StringTokenizer& tokenizer);

    class Entry : public CommandInfo
    {
      public:
        Entry(
            const std::string* const    name_ref,
            const char* const           syntax_ref,
            const char* const           description_ref,
            const argument_type         argument_ref,
            const cmd_func_type         cmd_func_ref
        ):
            CommandInfo(name_ref, syntax_ref, description_ref, argument_ref),
            cmd_func(cmd_func_ref)
        {
        }

        virtual ~Entry() noexcept
        {
        }

        const cmd_func_type cmd_func    {nullptr};
    };

    using CommandMap = QTree<std::string, Entry>;

    std::unique_ptr<CommandMap> cmd_map;

  public:
    CommandsBase()
    {
        cmd_map = std::unique_ptr<CommandMap>(new CommandMap(&comparators::compare_string));
    }

    virtual ~CommandsBase() noexcept
    {
        cmd_map->clear();
    }

    virtual void add_command(const Entry& command_entry)
    {
        try
        {
            cmd_map->insert(command_entry.name, &command_entry);
        }
        catch (dsaext::DuplicateInsertException&)
        {
            // Duplicate inserts ignored
        }
    }

    // Appends the commands that start with the specified upper-case prefix, in alphabetical order
    virtual void get_matching_commands(const std::string& prefix, std::vector<const CommandInfo*>& matches)
    {
        typename CommandMap::Node* cmd_node = cmd_map->get_ceiling_node(&prefix);
        if (cmd_node != nullptr)
        {
            typename CommandMap::ValuesIterator cmd_iter(*cmd_map, *cmd_node);
            while (cmd_iter.has_next())
            {
                const Entry* const cmd_entry = cmd_iter.next();
                if (cmd_entry->name->compare(0, prefix.length(), prefix) != 0)
                {
                    break;
                }
                matches.push_back(cmd_entry);
            }
        }
    }
};

#endif /* TERMINAL_COMMANDSBASE_H_ */
