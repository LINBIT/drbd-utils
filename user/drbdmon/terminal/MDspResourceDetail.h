#ifndef MDSPRESOURCEDETAIL_H
#define MDSPRESOURCEDETAIL_H

#include <default_types.h>
#include <terminal/MDspMenuBase.h>

class MDspResourceDetail : public MDspMenuBase
{
  public:
    MDspResourceDetail(const ComponentsHub& comp_hub);
    virtual ~MDspResourceDetail() noexcept;

    virtual void display_content() override;
    virtual void display_hotkeys() override;
    virtual uint64_t get_update_mask() noexcept override;
    virtual bool key_pressed(const uint32_t key) override;

    virtual void text_cursor_ops() override;

    virtual void display_activated() override;
    virtual void display_deactivated() override;

  private:
    void opt_actions();
    void opt_connections_list();
    void opt_volumes_list();
};

#endif /* MDSPRESOURCEDETAIL_H */
