#pragma once

#include "engine/sweep_config.hpp"
#include "specan/ui/panels/range_panel.hpp"

namespace specan::ui {

class SweepPanel final : public RangePanel {
    Q_OBJECT

  public:
    explicit SweepPanel(const SweepConfig& config, QWidget* parent = nullptr);

  signals:
    void config_changed(const specan::SweepConfig& config);

  private:
    SweepConfig config_;
};

} // namespace specan::ui
