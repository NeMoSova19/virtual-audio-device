#include "spectrum_widget.hpp"

#include <algorithm>

#include <QtGui/QLinearGradient>
#include <QtGui/QPainter>
#include <QtGui/QPaintEvent>

#include <vad/audio_engine.hpp>

namespace vad::app {

SpectrumWidget::SpectrumWidget(QWidget* const parent)
    : QWidget{parent},
      levels_(audio::default_spectrum_band_count, 0.0F) {
    setMinimumHeight(80);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setAccessibleName(QStringLiteral("Живой частотный спектр выбранного устройства"));
}

void SpectrumWidget::set_levels(const std::vector<float>& levels) {
    if (levels.empty()) {
        std::fill(levels_.begin(), levels_.end(), 0.0F);
    } else {
        levels_ = levels;
    }
    update();
}

void SpectrumWidget::paintEvent(QPaintEvent* const event) {
    QWidget::paintEvent(event);
    QPainter painter{this};
    painter.setRenderHint(QPainter::Antialiasing, true);

    const QRectF panel = QRectF{rect()}.adjusted(0.5, 0.5, -0.5, -0.5);
    painter.setPen(QPen{QColor{QStringLiteral("#263a59")}, 1.0});
    painter.setBrush(QColor{QStringLiteral("#0d1728")});
    painter.drawRoundedRect(panel, 10, 10);

    const QRectF graph = panel.adjusted(12, 10, -12, -29);
    painter.setPen(QPen{QColor{QStringLiteral("#21314a")}, 1.0, Qt::DashLine});
    for (const qreal ratio : {0.25, 0.5, 0.75}) {
        const qreal y = graph.bottom() - graph.height() * ratio;
        painter.drawLine(QPointF{graph.left(), y}, QPointF{graph.right(), y});
    }

    if (!levels_.empty()) {
        constexpr qreal gap = 2.0;
        const qreal bar_width = std::max<qreal>(
            1.0,
            (graph.width() - gap * static_cast<qreal>(levels_.size() - 1)) /
                static_cast<qreal>(levels_.size()));
        QLinearGradient gradient{graph.topLeft(), graph.bottomLeft()};
        gradient.setColorAt(0.0, QColor{QStringLiteral("#38cf82")});
        gradient.setColorAt(0.55, QColor{QStringLiteral("#27b7d8")});
        gradient.setColorAt(1.0, QColor{QStringLiteral("#2477f3")});
        painter.setPen(Qt::NoPen);
        painter.setBrush(gradient);

        qreal x = graph.left();
        for (const float raw_level : levels_) {
            const qreal level = std::clamp<qreal>(raw_level, 0.0, 1.0);
            const qreal bar_height = std::max<qreal>(2.0, graph.height() * level);
            painter.drawRoundedRect(
                QRectF{x, graph.bottom() - bar_height, bar_width, bar_height},
                std::min<qreal>(2.5, bar_width * 0.5),
                std::min<qreal>(2.5, bar_width * 0.5));
            x += bar_width + gap;
        }
    }

    painter.setPen(QColor{QStringLiteral("#7286a3")});
    QFont label_font = painter.font();
    label_font.setPointSizeF(std::max(8.0, label_font.pointSizeF() - 1.0));
    painter.setFont(label_font);
    const QRectF labels = panel.adjusted(12, panel.height() - 27, -12, -8);
    painter.drawText(labels, Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("35 Гц"));
    painter.drawText(labels, Qt::AlignCenter, QStringLiteral("1 кГц"));
    painter.drawText(labels, Qt::AlignRight | Qt::AlignVCenter, QStringLiteral("20 кГц"));
}

}  // namespace vad::app
