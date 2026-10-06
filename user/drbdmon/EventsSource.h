#ifndef EVENTSSOURCE_H
#define EVENTSSOURCE_H

#include <default_types.h>
#include <string>

class EventsSource
{
  public:
    virtual ~EventsSource() noexcept
    {
    }

    // @throws std::bad_alloc, EventSourceException
    virtual void spawn_source(const std::string* const save_file_path_ptr) = 0;

    // @throws EventsSourceException
    virtual void cleanup_child_processes() = 0;
};

#endif /* EVENTSSOURCE_H */
