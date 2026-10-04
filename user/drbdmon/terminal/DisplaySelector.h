#ifndef DISPLAYSELECTOR_H
#define DISPLAYSELECTOR_H

#include <default_types.h>
#include <terminal/DisplayId.h>
#include <terminal/ModularDisplay.h>
#include <string>
#include <vector>

class DisplaySelector
{
  public:
    virtual ~DisplaySelector() noexcept
    {
    }

    virtual bool switch_to_display(const std::string& display_name) = 0;
    // Appends the names of the displays that switch_to_display accepts, in alphabetical order
    virtual void get_display_names(std::vector<std::string>& names) = 0;
    virtual void switch_to_display(const DisplayId::display_page display_id) = 0;
    virtual void leave_display() = 0;
    virtual bool can_leave_display() = 0;
    virtual DisplayId::display_page get_active_page() = 0;
    virtual ModularDisplay& get_active_display() = 0;
    virtual void synchronize_displays() = 0;

    // Called to indicate that the display controller should refresh the
    // display after handling key or mouse actions
    virtual void refresh_display() = 0;
};

#endif /* DISPLAYSELECTOR_H */
