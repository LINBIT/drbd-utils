#ifndef CONFIGOPTION_H
#define	CONFIGOPTION_H

#include <default_types.h>
#include <stdexcept>
#include <string>

#include <Configurable.h>

class ConfigOption
{
  public:
    ConfigOption(bool make_flag, const std::string& key_ref);
    virtual ~ConfigOption() noexcept;

    const bool is_flag;
    const std::string& key;
};

#endif	/* CONFIGOPTION_H */
