#pragma once

#include "radio/radio.hpp"
#include "specan/ui/panels/section.hpp"

namespace specan::ui {

class GainPanel final : public Section {
    Q_OBJECT

  public:
    GainPanel(int gain_db, bool is_automatic, QWidget* parent = nullptr);

  signals:
    void gain_changed(int gain_db, bool is_automatic);

  private:
    int gain_db_;
};

} // namespace specan::ui
