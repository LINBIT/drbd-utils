#ifndef MDSPPEERVOLUMEDETAIL_H
#define MDSPPEERVOLUMEDETAIL_H

#include <default_types.h>
#include <terminal/MDspMenuBase.h>

class MDspPeerVolumeDetail : public MDspMenuBase
{
  public:
    MDspPeerVolumeDetail(const ComponentsHub& comp_hub);
    virtual ~MDspPeerVolumeDetail() noexcept;

    virtual void display_content() override;
    virtual void display_hotkeys() override;
    virtual uint64_t get_update_mask() noexcept override;
    virtual bool key_pressed(const uint32_t key) override;

    virtual void text_cursor_ops() override;

    virtual void display_activated() override;
    virtual void display_deactivated() override;

  private:
    void opt_actions();
    bool is_action_available();
};

#endif /* MDSPPEERVOLUMEDETAIL_H */
