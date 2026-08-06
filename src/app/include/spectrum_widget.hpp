#pragma once

#include <vector>

#include <QtWidgets/QWidget>

class QPaintEvent;

namespace vad::app {

class SpectrumWidget final : public QWidget {
public:
    explicit SpectrumWidget(QWidget* parent = nullptr);

    void set_levels(const std::vector<float>& levels);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    std::vector<float> levels_;
};

}  // namespace vad::app
