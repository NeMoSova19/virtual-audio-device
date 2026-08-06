#include "main_window.hpp"
#include "spectrum_widget.hpp"

#include <Windows.h>

#include <algorithm>
#include <array>
#include <utility>

#include <QtCore/QMetaObject>
#include <QtCore/QSignalBlocker>
#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QString>
#include <QtCore/QStandardPaths>
#include <QtCore/QTimer>
#include <QtCore/QUrl>
#include <QtGui/QAction>
#include <QtGui/QCloseEvent>
#include <QtGui/QIcon>
#include <QtGui/QPainter>
#include <QtGui/QPixmap>
#include <QtGui/QPolygonF>
#include <QtWidgets/QApplication>
#include <QtWidgets/QComboBox>
#include <QtWidgets/QFileDialog>
#include <QtWidgets/QFrame>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QLabel>
#include <QtWidgets/QProgressBar>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QMenu>
#include <QtWidgets/QSystemTrayIcon>
#include <QtWidgets/QVBoxLayout>

#include <vad/errors.hpp>
#include <vad/product.hpp>

namespace vad::app {
namespace {

constexpr DWORD ipc_timeout_ms = 2'000;
constexpr bool physical_loopback_mode = true;
constexpr std::uint32_t gui_recording_duration_ms = 10'000;

QString format_hresult(const HRESULT result) {
    std::array<wchar_t, 512> buffer{};
    const DWORD length = FormatMessageW(
        FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr,
        static_cast<DWORD>(result),
        0,
        buffer.data(),
        static_cast<DWORD>(buffer.size()),
        nullptr);

    QString description;
    if (length != 0) {
        description = QString::fromWCharArray(buffer.data(), static_cast<qsizetype>(length)).trimmed();
    }

    const QString code = QStringLiteral("0x%1").arg(
        static_cast<quint32>(result),
        8,
        16,
        QLatin1Char('0'));
    return description.isEmpty()
        ? code.toUpper()
        : QStringLiteral("%1 — %2").arg(code.toUpper(), description);
}

bool is_service_unavailable(const HRESULT result) noexcept {
    return result == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) ||
        result == HRESULT_FROM_WIN32(ERROR_PIPE_BUSY) ||
        result == HRESULT_FROM_WIN32(ERROR_SEM_TIMEOUT) ||
        result == HRESULT_FROM_WIN32(ERROR_TIMEOUT);
}

QString command_progress_text(const ipc::Command command) {
    switch (command) {
    case ipc::Command::enable:
        return QStringLiteral("Создаём виртуальные наушники…");
    case ipc::Command::disable:
        return QStringLiteral("Отключаем виртуальные наушники…");
    case ipc::Command::status:
        return QStringLiteral("Проверяем состояние службы…");
    }

    return QStringLiteral("Выполняем операцию…");
}

QIcon make_tray_icon(const QColor& color) {
    QPixmap pixmap{64, 64};
    pixmap.fill(Qt::transparent);

    QPainter painter{&pixmap};
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setPen(Qt::NoPen);
    painter.setBrush(color);
    painter.drawEllipse(QRectF{3, 3, 58, 58});

    QPen headset_pen{Qt::white, 5.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin};
    painter.setPen(headset_pen);
    painter.setBrush(Qt::NoBrush);
    painter.drawArc(QRectF{16, 14, 32, 34}, 0, 180 * 16);
    painter.drawLine(QPointF{16, 31}, QPointF{16, 46});
    painter.drawLine(QPointF{48, 31}, QPointF{48, 46});
    painter.drawLine(QPointF{16, 46}, QPointF{22, 46});
    painter.drawLine(QPointF{42, 46}, QPointF{48, 46});

    return QIcon{pixmap};
}

QIcon make_record_icon() {
    QPixmap pixmap{24, 24};
    pixmap.fill(Qt::transparent);
    QPainter painter{&pixmap};
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setPen(Qt::NoPen);
    painter.setBrush(Qt::white);
    painter.drawEllipse(QRectF{6, 6, 12, 12});
    return QIcon{pixmap};
}

enum class MediaGlyph {
    play,
    pause,
    stop,
};

QIcon make_media_icon(const MediaGlyph glyph) {
    QPixmap pixmap{24, 24};
    pixmap.fill(Qt::transparent);
    QPainter painter{&pixmap};
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setPen(Qt::NoPen);
    painter.setBrush(Qt::white);

    switch (glyph) {
    case MediaGlyph::play:
        painter.drawPolygon(QPolygonF{
            QPointF{6, 4}, QPointF{6, 20}, QPointF{19, 12}});
        break;
    case MediaGlyph::pause:
        painter.drawRect(QRectF{6, 5, 4, 14});
        painter.drawRect(QRectF{14, 5, 4, 14});
        break;
    case MediaGlyph::stop:
        painter.drawRect(QRectF{6, 6, 12, 12});
        break;
    }
    return QIcon{pixmap};
}

bool send_media_key(const WORD virtual_key) noexcept {
    std::array<INPUT, 2> inputs{};
    inputs[0].type = INPUT_KEYBOARD;
    inputs[0].ki.wVk = virtual_key;
    inputs[1] = inputs[0];
    inputs[1].ki.dwFlags = KEYEVENTF_KEYUP;
    return SendInput(
        static_cast<UINT>(inputs.size()),
        inputs.data(),
        sizeof(INPUT)) == static_cast<UINT>(inputs.size());
}

}  // namespace

MainWindow::MainWindow(
    const bool auto_refresh,
    const bool enable_system_tray,
    QWidget* const parent)
    : QWidget{parent} {
    worker_pool_.setMaxThreadCount(1);
    worker_pool_.setExpiryTimeout(10'000);

    setObjectName(QStringLiteral("rootWindow"));
    build_interface();
    setup_system_tray(enable_system_tray);
    if constexpr (physical_loopback_mode) {
        set_physical_busy(false);
        status_title_->setText(QStringLiteral("Проверяем аудиоустройства…"));
        status_detail_->clear();
        status_detail_->hide();
        status_dot_->setStyleSheet(QStringLiteral(
            "background: #6f819b; border: 3px solid #6f819b; border-radius: 7px;"));
    } else {
        apply_device_state(DeviceState::off);
    }
    setWindowTitle(QStringLiteral("Virtual Audio Device"));
    setMinimumSize(620, 620);
    resize(680, 650);

    if (auto_refresh) {
        QTimer::singleShot(0, this, [this] {
            if constexpr (physical_loopback_mode) {
                refresh_physical_endpoints();
                endpoint_refresh_timer_->start();
            } else {
                dispatch(ipc::Command::status);
            }
        });
    }
}

MainWindow::~MainWindow() {
    if (endpoint_refresh_timer_ != nullptr) {
        endpoint_refresh_timer_->stop();
    }
    if (spectrum_timer_ != nullptr) {
        spectrum_timer_->stop();
    }
    spectrum_analyzer_.stop();
    worker_pool_.clear();
    worker_pool_.waitForDone();
    audio::RecordingReport ignored;
    static_cast<void>(recording_session_.stop(ignored));
}

void MainWindow::closeEvent(QCloseEvent* const event) {
    const bool tray_is_reachable =
        tray_icon_ != nullptr &&
        tray_icon_->isVisible() &&
        QSystemTrayIcon::isSystemTrayAvailable();
    if (!quit_requested_ && tray_is_reachable) {
        hide();
        event->ignore();

        if (!tray_notification_shown_) {
            if (QSystemTrayIcon::supportsMessages()) {
                tray_icon_->showMessage(
                    QStringLiteral("Virtual Audio Device"),
                    QStringLiteral("Приложение продолжает работу в области уведомлений."),
                    QSystemTrayIcon::Information,
                    3'000);
            }
            tray_notification_shown_ = true;
        }
        return;
    }

    QWidget::closeEvent(event);
}

void MainWindow::build_interface() {
    setStyleSheet(QStringLiteral(R"(
        QWidget {
            color: #e8eef9;
            font-size: 14px;
        }
        QWidget#rootWindow { background: #0b1220; }
        QLabel { background: transparent; }
        QFrame#headerCard, QFrame#statusCard, QFrame#formatCard,
        QFrame#playbackCard, QFrame#recordingCard {
            background: #121c2e;
            border: 1px solid #22314a;
            border-radius: 16px;
        }
        QLabel#logo {
            background: #2477f3;
            border-radius: 22px;
            color: white;
            font-size: 25px;
            font-weight: 700;
        }
        QLabel#title {
            color: #ffffff;
            font-size: 23px;
            font-weight: 700;
        }
        QLabel#subtitle, QLabel#muted {
            color: #8fa1ba;
        }
        QLabel#statusTitle {
            color: #ffffff;
            font-size: 20px;
            font-weight: 650;
        }
        QLabel#statusDetail {
            color: #a9b8cc;
            font-size: 14px;
        }
        QLabel#error {
            background: #321922;
            border: 1px solid #713043;
            border-radius: 10px;
            color: #ffb8c4;
            padding: 10px 12px;
        }
        QPushButton {
            border: 0;
            border-radius: 11px;
            font-size: 15px;
            font-weight: 650;
            min-height: 44px;
            padding: 0 22px;
        }
        QPushButton#recordButton {
            background: #2477f3;
            color: white;
        }
        QPushButton#recordButton:hover { background: #3686ff; }
        QPushButton#pauseButton, QPushButton#playbackButton {
            background: #25344c;
            color: #eef4ff;
        }
        QPushButton#pauseButton:hover, QPushButton#playbackButton:hover {
            background: #30425f;
        }
        QPushButton#playbackPrimaryButton {
            background: #2477f3;
            color: white;
        }
        QPushButton#playbackPrimaryButton:hover { background: #3686ff; }
        QPushButton#stopButton {
            background: #321922;
            border: 1px solid #713043;
            color: #ffb8c4;
        }
        QPushButton#stopButton:hover { background: #45202d; }
        QPushButton:disabled {
            background: #182235;
            color: #60718a;
            border-color: #25344c;
        }
        QPushButton#recordButton:disabled, QPushButton#pauseButton:disabled,
        QPushButton#stopButton:disabled {
            background: #182235;
            color: #60718a;
        }
        QPushButton#stopButton:disabled { border-color: #25344c; }
        QComboBox {
            background: #18263d;
            border: 1px solid #2a3d5d;
            border-radius: 10px;
            color: #e8eef9;
            min-height: 40px;
            padding: 0 12px;
        }
        QComboBox:disabled { color: #60718a; }
        QProgressBar {
            background: #18243a;
            border: 0;
            border-radius: 2px;
            max-height: 4px;
            min-height: 4px;
        }
        QProgressBar::chunk { background: #2477f3; border-radius: 2px; }
    )"));

    auto* const root = new QVBoxLayout{this};
    root->setContentsMargins(28, 26, 28, 22);
    root->setSpacing(12);

    auto* const header = new QFrame;
    header->setObjectName(QStringLiteral("headerCard"));
    auto* const header_layout = new QHBoxLayout{header};
    header_layout->setContentsMargins(18, 16, 18, 16);
    header_layout->setSpacing(14);

    auto* const logo = new QLabel{QStringLiteral("♪")};
    logo->setObjectName(QStringLiteral("logo"));
    logo->setAlignment(Qt::AlignCenter);
    logo->setFixedSize(44, 44);
    header_layout->addWidget(logo);

    auto* const heading = new QVBoxLayout;
    heading->setSpacing(1);
    auto* const title = new QLabel{QStringLiteral("Virtual Audio Device")};
    title->setObjectName(QStringLiteral("title"));
    auto* const subtitle = new QLabel{QStringLiteral(
        "Запись физического выхода через WASAPI loopback")};
    subtitle->setObjectName(QStringLiteral("subtitle"));
    heading->addWidget(title);
    heading->addWidget(subtitle);
    header_layout->addLayout(heading, 1);

    root->addWidget(header);

    auto* const status_card = new QFrame;
    status_card->setObjectName(QStringLiteral("statusCard"));
    auto* const status_layout = new QVBoxLayout{status_card};
    status_layout->setContentsMargins(22, 20, 22, 20);
    status_layout->setSpacing(10);

    auto* const status_row = new QHBoxLayout;
    status_row->setSpacing(12);
    status_dot_ = new QLabel;
    status_dot_->setFixedSize(14, 14);
    status_row->addWidget(status_dot_, 0, Qt::AlignVCenter);

    auto* const status_copy = new QVBoxLayout;
    status_copy->setSpacing(4);
    status_title_ = new QLabel;
    status_title_->setObjectName(QStringLiteral("statusTitle"));
    status_detail_ = new QLabel;
    status_detail_->setObjectName(QStringLiteral("statusDetail"));
    status_detail_->setWordWrap(true);
    status_copy->addWidget(status_title_);
    status_copy->addWidget(status_detail_);
    status_row->addLayout(status_copy, 1);
    status_layout->addLayout(status_row);

    progress_ = new QProgressBar;
    progress_->setRange(0, 0);
    progress_->setTextVisible(false);
    progress_->hide();
    status_layout->addWidget(progress_);

    error_label_ = new QLabel;
    error_label_->setObjectName(QStringLiteral("error"));
    error_label_->setWordWrap(true);
    error_label_->hide();
    status_layout->addWidget(error_label_);
    root->addWidget(status_card);

    auto* const format_card = new QFrame;
    format_card->setObjectName(QStringLiteral("formatCard"));
    auto* const format_layout = new QVBoxLayout{format_card};
    format_layout->setContentsMargins(20, 14, 20, 14);
    format_layout->setSpacing(8);
    auto* const format_title = new QLabel{QStringLiteral("Источник записи")};
    format_title->setObjectName(QStringLiteral("muted"));
    format_layout->addWidget(format_title);

    endpoint_combo_ = new QComboBox;
    endpoint_combo_->setAccessibleName(QStringLiteral("Физическое устройство для loopback-записи"));
    format_layout->addWidget(endpoint_combo_);

    spectrum_widget_ = new SpectrumWidget;
    format_layout->addWidget(spectrum_widget_);
    connect(
        endpoint_combo_,
        &QComboBox::currentIndexChanged,
        this,
        [this](const int) {
            restart_spectrum_analyzer();
        });

    root->addWidget(format_card);

    enable_button_ = new QPushButton{this};
    enable_button_->hide();
    connect(enable_button_, &QPushButton::clicked, this, [this] {
        if constexpr (!physical_loopback_mode) {
            dispatch(ipc::Command::enable);
        }
    });

    disable_button_ = new QPushButton{this};
    disable_button_->hide();
    connect(disable_button_, &QPushButton::clicked, this, [this] {
        if constexpr (!physical_loopback_mode) {
            dispatch(ipc::Command::disable);
        }
    });

    auto* const playback_card = new QFrame;
    playback_card->setObjectName(QStringLiteral("playbackCard"));
    auto* const playback_layout = new QVBoxLayout{playback_card};
    playback_layout->setContentsMargins(20, 16, 20, 18);
    playback_layout->setSpacing(10);
    auto* const playback_title = new QLabel{QStringLiteral("Воспроизведение на ПК")};
    playback_title->setObjectName(QStringLiteral("muted"));
    playback_layout->addWidget(playback_title);

    auto* const playback_actions = new QHBoxLayout;
    playback_actions->setSpacing(10);
    auto add_media_button = [this, playback_actions](
                                const QString& text,
                                const QString& accessible_name,
                                const WORD virtual_key,
                                const bool primary) {
        auto* const button = new QPushButton{text};
        button->setObjectName(primary
            ? QStringLiteral("playbackPrimaryButton")
            : QStringLiteral("playbackButton"));
        button->setAccessibleName(accessible_name);
        button->setToolTip(accessible_name);
        connect(button, &QPushButton::clicked, this, [this, virtual_key] {
            if (!send_media_key(virtual_key)) {
                show_error(QStringLiteral("Windows не приняла мультимедийную команду."));
            } else {
                clear_error();
            }
        });
        playback_actions->addWidget(button, primary ? 2 : 1);
    };
    add_media_button(
        QStringLiteral("│◀  Предыдущий"),
        QStringLiteral("Предыдущий трек"),
        VK_MEDIA_PREV_TRACK,
        false);
    add_media_button(
        QStringLiteral("▶Ⅱ  Воспроизвести / пауза"),
        QStringLiteral("Воспроизвести или поставить на паузу"),
        VK_MEDIA_PLAY_PAUSE,
        true);
    add_media_button(
        QStringLiteral("▶│  Следующий"),
        QStringLiteral("Следующий трек"),
        VK_MEDIA_NEXT_TRACK,
        false);
    playback_layout->addLayout(playback_actions);
    root->addWidget(playback_card);

    auto* const recording_card = new QFrame;
    recording_card->setObjectName(QStringLiteral("recordingCard"));
    auto* const recording_layout = new QVBoxLayout{recording_card};
    recording_layout->setContentsMargins(20, 16, 20, 18);
    recording_layout->setSpacing(10);
    auto* const recording_title = new QLabel{QStringLiteral("Запись")};
    recording_title->setObjectName(QStringLiteral("muted"));
    recording_layout->addWidget(recording_title);

    auto* const recording_actions = new QHBoxLayout;
    recording_actions->setSpacing(10);

    recording_start_button_ = new QPushButton{QStringLiteral("Начать запись")};
    recording_start_button_->setObjectName(QStringLiteral("recordButton"));
    recording_start_button_->setIcon(make_record_icon());
    recording_start_button_->setAccessibleName(QStringLiteral("Начать непрерывную loopback-запись"));
    connect(recording_start_button_, &QPushButton::clicked, this, [this] {
        start_continuous_recording();
    });
    recording_actions->addWidget(recording_start_button_, 2);

    recording_pause_button_ = new QPushButton{QStringLiteral("Пауза")};
    recording_pause_button_->setObjectName(QStringLiteral("pauseButton"));
    recording_pause_button_->setIcon(make_media_icon(MediaGlyph::pause));
    recording_pause_button_->setAccessibleName(QStringLiteral("Поставить запись на паузу"));
    recording_pause_button_->setEnabled(false);
    connect(recording_pause_button_, &QPushButton::clicked, this, [this] {
        toggle_continuous_recording_pause();
    });
    recording_actions->addWidget(recording_pause_button_, 1);

    recording_stop_button_ = new QPushButton{QStringLiteral("Остановить")};
    recording_stop_button_->setObjectName(QStringLiteral("stopButton"));
    recording_stop_button_->setIcon(make_media_icon(MediaGlyph::stop));
    recording_stop_button_->setAccessibleName(QStringLiteral("Остановить и сохранить запись"));
    recording_stop_button_->setEnabled(false);
    connect(recording_stop_button_, &QPushButton::clicked, this, [this] {
        stop_continuous_recording();
    });
    recording_actions->addWidget(recording_stop_button_, 1);
    recording_layout->addLayout(recording_actions);
    root->addWidget(recording_card);

    recording_status_timer_ = new QTimer{this};
    recording_status_timer_->setInterval(250);
    connect(recording_status_timer_, &QTimer::timeout, this, [this] {
        update_continuous_recording_status();
    });

    endpoint_refresh_timer_ = new QTimer{this};
    endpoint_refresh_timer_->setInterval(2'000);
    connect(endpoint_refresh_timer_, &QTimer::timeout, this, [this] {
        refresh_physical_endpoints();
    });

    spectrum_timer_ = new QTimer{this};
    spectrum_timer_->setInterval(40);
    connect(spectrum_timer_, &QTimer::timeout, this, [this] {
        update_spectrum();
    });
    spectrum_timer_->start();

    root->addStretch(1);
}

void MainWindow::setup_system_tray(const bool enabled) {
    if (!enabled) {
        return;
    }

    tray_icon_ = new QSystemTrayIcon{this};
    auto* const tray_menu = new QMenu{this};

    tray_status_action_ = tray_menu->addAction(QStringLiteral("Состояние: проверяется"));
    tray_status_action_->setEnabled(false);
    tray_menu->addSeparator();

    QAction* const show_action = tray_menu->addAction(QStringLiteral("Показать окно"));
    tray_menu->setDefaultAction(show_action);
    connect(show_action, &QAction::triggered, this, [this] {
        show_from_tray();
    });

    tray_menu->addSeparator();
    tray_enable_action_ = tray_menu->addAction(QStringLiteral("Начать запись…"));
    connect(tray_enable_action_, &QAction::triggered, this, [this] {
        if constexpr (physical_loopback_mode) {
            show_from_tray();
            start_continuous_recording();
        } else {
            dispatch(ipc::Command::enable);
        }
    });

    tray_disable_action_ = tray_menu->addAction(QStringLiteral("Выключить устройство"));
    connect(tray_disable_action_, &QAction::triggered, this, [this] {
        if constexpr (!physical_loopback_mode) {
            dispatch(ipc::Command::disable);
        }
    });
    tray_disable_action_->setVisible(!physical_loopback_mode);

    tray_menu->addSeparator();
    QAction* const exit_action = tray_menu->addAction(QStringLiteral("Выход"));
    connect(exit_action, &QAction::triggered, this, [this] {
        request_exit();
    });

    connect(
        tray_icon_,
        &QSystemTrayIcon::activated,
        this,
        [this](const QSystemTrayIcon::ActivationReason reason) {
            if (reason == QSystemTrayIcon::Trigger ||
                reason == QSystemTrayIcon::DoubleClick) {
                show_from_tray();
            }
        });

    tray_icon_->setContextMenu(tray_menu);
    tray_icon_->setIcon(make_tray_icon(QColor{QStringLiteral("#6f819b")}));
    tray_icon_->setToolTip(QStringLiteral("Virtual Audio Device — физический loopback"));
    tray_icon_->show();
    sync_tray_actions();
}

void MainWindow::refresh_physical_endpoints() {
    const auto state = recording_session_.state();
    const bool recording_active =
        state == audio::RecordingSessionState::starting ||
        state == audio::RecordingSessionState::recording ||
        state == audio::RecordingSessionState::paused ||
        state == audio::RecordingSessionState::stopping;
    if (busy_ || endpoint_refresh_in_progress_ || recording_active) {
        return;
    }

    endpoint_refresh_in_progress_ = true;
    worker_pool_.start([this] {
        std::vector<audio::RenderEndpoint> endpoints;
        const HRESULT result = audio::enumerate_active_render_endpoints(endpoints);
        QMetaObject::invokeMethod(
            this,
            [this, result, endpoints = std::move(endpoints)] {
                apply_physical_endpoints(result, endpoints);
            },
            Qt::QueuedConnection);
    });
}

void MainWindow::apply_physical_endpoints(
    const HRESULT result,
    const std::vector<audio::RenderEndpoint>& endpoints) {
    endpoint_refresh_in_progress_ = false;
    if (busy_) {
        return;
    }

    if (FAILED(result)) {
        if (endpoint_combo_->count() == 0) {
            status_title_->setText(QStringLiteral("Не удалось получить устройства"));
            status_detail_->clear();
            status_detail_->hide();
            status_dot_->setStyleSheet(QStringLiteral(
                "background: #f05d72; border: 3px solid #f05d72; border-radius: 7px;"));
            show_error(format_hresult(result));
            update_tray_appearance(
                QColor{QStringLiteral("#f05d72")},
                QStringLiteral("ошибка Core Audio"));
        }
        update_recording_controls();
        return;
    }

    const auto default_endpoint = std::find_if(
        endpoints.begin(),
        endpoints.end(),
        [](const audio::RenderEndpoint& endpoint) {
            return endpoint.is_default;
        });
    const bool has_default_endpoint = default_endpoint != endpoints.end();
    const QString new_default_id = has_default_endpoint
        ? QString::fromStdWString(default_endpoint->id)
        : QString{};
    const QString default_label = has_default_endpoint
        ? QStringLiteral("Устройство по умолчанию — %1")
              .arg(QString::fromStdWString(default_endpoint->name))
        : QString{};

    const int default_item_count = has_default_endpoint ? 1 : 0;
    bool endpoint_list_unchanged =
        default_endpoint_id_ == new_default_id &&
        endpoint_combo_->count() ==
            static_cast<int>(endpoints.size()) + default_item_count;
    int combo_index = 0;
    if (endpoint_list_unchanged && has_default_endpoint) {
        endpoint_list_unchanged =
            endpoint_combo_->itemData(0).toString().isEmpty() &&
            endpoint_combo_->itemText(0) == default_label;
        combo_index = 1;
    }
    for (std::size_t endpoint_index = 0;
         endpoint_list_unchanged && endpoint_index < endpoints.size();
         ++endpoint_index, ++combo_index) {
        endpoint_list_unchanged =
            endpoint_combo_->itemData(combo_index).toString() ==
                QString::fromStdWString(endpoints[endpoint_index].id) &&
            endpoint_combo_->itemText(combo_index) ==
                QString::fromStdWString(endpoints[endpoint_index].name);
    }
    if (endpoint_status_initialized_ && endpoint_list_unchanged) {
        update_recording_controls();
        restart_spectrum_analyzer();
        return;
    }

    const bool had_endpoint = endpoint_combo_->count() != 0;
    const bool selected_default =
        endpoint_combo_->currentIndex() == 0 &&
        endpoint_combo_->currentData().toString().isEmpty();
    const QString selected_id = endpoint_combo_->currentData().toString();
    const QSignalBlocker endpoint_signals{endpoint_combo_};
    endpoint_combo_->clear();
    int default_index = -1;
    int selected_index = -1;
    if (has_default_endpoint) {
        default_index = endpoint_combo_->count();
        endpoint_combo_->addItem(default_label, QString{});
    }
    for (const auto& endpoint : endpoints) {
        const int index = endpoint_combo_->count();
        endpoint_combo_->addItem(
            QString::fromStdWString(endpoint.name),
            QString::fromStdWString(endpoint.id));
        if (!selected_id.isEmpty() &&
            selected_id == QString::fromStdWString(endpoint.id)) {
            selected_index = index;
        }
    }
    default_endpoint_id_ = new_default_id;
    if (selected_default && default_index >= 0) {
        endpoint_combo_->setCurrentIndex(default_index);
    } else if (selected_index >= 0) {
        endpoint_combo_->setCurrentIndex(selected_index);
    } else if (default_index >= 0) {
        endpoint_combo_->setCurrentIndex(default_index);
    }

    const bool has_endpoint = endpoint_combo_->count() != 0;
    const bool availability_changed = had_endpoint != has_endpoint;
    if (!endpoint_status_initialized_ || availability_changed) {
        clear_error();
        status_detail_->clear();
        status_detail_->hide();
        status_dot_->setStyleSheet(QStringLiteral(
            "background: %1; border: 3px solid %1; border-radius: 7px;")
            .arg(has_endpoint ? QStringLiteral("#38cf82") : QStringLiteral("#6f819b")));
        status_title_->setText(has_endpoint
            ? QStringLiteral("Готово к loopback-записи")
            : QStringLiteral("Нет активных устройств вывода"));
        update_tray_appearance(
            QColor{has_endpoint ? QStringLiteral("#38cf82") : QStringLiteral("#6f819b")},
            status_title_->text());
    }
    endpoint_status_initialized_ = true;
    update_recording_controls();
    restart_spectrum_analyzer();
}

void MainWindow::start_physical_recording() {
    if (busy_ || endpoint_combo_->currentIndex() < 0) {
        return;
    }

    const QString output_path = choose_recording_path(QStringLiteral("loopback-test"));
    if (output_path.isEmpty()) {
        return;
    }

    audio::RecordingOptions options;
    options.source_endpoint_id = endpoint_combo_->currentData().toString().toStdWString();
    options.output_path = output_path.toStdWString();
    options.duration_ms = gui_recording_duration_ms;

    set_physical_busy(true, QStringLiteral(
        "Идёт тестовая запись 10 секунд… Не переключайте устройство воспроизведения."));
    worker_pool_.start([this, options = std::move(options), output_path] {
        audio::RecordingReport report;
        const HRESULT result = audio::record_loopback_to_wav(options, report);
        QMetaObject::invokeMethod(
            this,
            [this, result, report, output_path] {
                apply_physical_recording(result, report, output_path);
            },
            Qt::QueuedConnection);
    });
}

QString MainWindow::choose_recording_path(const QString& name_prefix) {
    QString base_directory = QStandardPaths::writableLocation(QStandardPaths::MusicLocation);
    if (base_directory.isEmpty()) {
        base_directory = QDir::homePath();
    }
    base_directory = QDir{base_directory}.filePath(QStringLiteral("Virtual Audio Device"));
    if (!QDir{}.mkpath(base_directory)) {
        show_error(QStringLiteral("Не удалось создать папку для записей: %1").arg(base_directory));
        return {};
    }

    const QString suggested_name = QStringLiteral("%1-%2.wav")
        .arg(name_prefix, QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss")));
    const QString suggested_path = QDir{base_directory}.filePath(suggested_name);
    const QString output_path = QFileDialog::getSaveFileName(
        this,
        QStringLiteral("Сохранить несжатую loopback-запись"),
        suggested_path,
        QStringLiteral("Wave audio (*.wav)"));
    if (output_path.isEmpty()) {
        return {};
    }
    if (QFileInfo::exists(output_path)) {
        show_error(QStringLiteral(
            "Безопасная запись не перезаписывает существующие файлы. Выберите новое имя."));
        return {};
    }
    return output_path;
}

void MainWindow::apply_physical_recording(
    const HRESULT result,
    const audio::RecordingReport& report,
    const QString& output_path) {
    set_physical_busy(false);

    if (FAILED(result)) {
        status_dot_->setStyleSheet(QStringLiteral(
            "background: #f05d72; border: 3px solid #f05d72; border-radius: 7px;"));
        status_title_->setText(QStringLiteral("Ошибка loopback-записи"));
        status_detail_->setText(QStringLiteral(
            "Проверьте, что выбранное устройство осталось подключено и активно."));
        show_error(format_hresult(result));
        update_tray_appearance(
            QColor{QStringLiteral("#f05d72")},
            QStringLiteral("ошибка записи"));
        return;
    }

    clear_error();
    const bool has_audio_data = report.data_bytes != 0 && report.loopback.frames != 0;
    status_dot_->setStyleSheet(QStringLiteral(
        "background: %1; border: 3px solid %1; border-radius: 7px;")
        .arg(has_audio_data ? QStringLiteral("#38cf82") : QStringLiteral("#f0b64c")));
    status_title_->setText(has_audio_data
        ? QStringLiteral("Несжатый WAV сохранён")
        : QStringLiteral("WAV сохранён, но источник молчал"));
    const QString sample_format = report.file_format.ieee_float
        ? QStringLiteral("Float32")
        : QStringLiteral("PCM %1-bit").arg(report.file_format.valid_bits_per_sample);
    status_detail_->setText(QStringLiteral(
        "%1 Гц, %2 канала, %3; %4 кадров, %5 байт данных.\n%6")
        .arg(report.file_format.sample_rate)
        .arg(report.file_format.channels)
        .arg(sample_format)
        .arg(report.loopback.frames)
        .arg(report.data_bytes)
        .arg(QDir::toNativeSeparators(output_path)));
    update_tray_appearance(
        QColor{has_audio_data ? QStringLiteral("#38cf82") : QStringLiteral("#f0b64c")},
        status_title_->text());
}

void MainWindow::start_continuous_recording() {
    if (busy_ || endpoint_combo_->currentIndex() < 0) {
        return;
    }

    const std::wstring source_endpoint_id =
        endpoint_combo_->currentData().toString().toStdWString();
    const QString output_path = choose_recording_path(QStringLiteral("loopback"));
    if (output_path.isEmpty()) {
        return;
    }

    audio::ContinuousRecordingOptions options;
    options.source_endpoint_id = source_endpoint_id;
    options.output_path = output_path.toStdWString();
    set_physical_busy(true, QStringLiteral("Запускаем непрерывную loopback-запись…"));
    worker_pool_.start([this, options = std::move(options), output_path] {
        const HRESULT result = recording_session_.start(options);
        QMetaObject::invokeMethod(
            this,
            [this, result, output_path] {
                apply_continuous_recording_start(result, output_path);
            },
            Qt::QueuedConnection);
    });
}

void MainWindow::apply_continuous_recording_start(
    const HRESULT result,
    const QString& output_path) {
    set_physical_busy(false);
    if (FAILED(result)) {
        status_dot_->setStyleSheet(QStringLiteral(
            "background: #f05d72; border: 3px solid #f05d72; border-radius: 7px;"));
        status_title_->setText(QStringLiteral("Не удалось начать запись"));
        status_detail_->setText(QStringLiteral(
            "Проверьте, что выбранный аудиовыход подключён и активен."));
        status_detail_->show();
        show_error(format_hresult(result));
        update_recording_controls();
        return;
    }

    clear_error();
    continuous_output_path_ = output_path;
    recording_paused_total_ms_ = 0;
    recording_pause_started_ms_ = 0;
    recording_elapsed_.start();
    recording_status_timer_->start();
    status_dot_->setStyleSheet(QStringLiteral(
        "background: #f05d72; border: 3px solid #f05d72; border-radius: 7px;"));
    status_title_->setText(QStringLiteral("Идёт запись"));
    update_continuous_recording_status();
    update_recording_controls();
}

void MainWindow::toggle_continuous_recording_pause() {
    const auto state = recording_session_.state();
    HRESULT result = HRESULT_FROM_WIN32(ERROR_INVALID_STATE);
    if (state == audio::RecordingSessionState::recording) {
        result = recording_session_.pause();
        if (SUCCEEDED(result)) {
            recording_pause_started_ms_ = recording_elapsed_.elapsed();
            recording_pause_button_->setText(QStringLiteral("Продолжить"));
            recording_pause_button_->setIcon(make_media_icon(MediaGlyph::play));
            recording_pause_button_->setAccessibleName(QStringLiteral("Продолжить запись"));
            status_title_->setText(QStringLiteral("Запись на паузе"));
        }
    } else if (state == audio::RecordingSessionState::paused) {
        result = recording_session_.resume();
        if (SUCCEEDED(result)) {
            recording_paused_total_ms_ +=
                recording_elapsed_.elapsed() - recording_pause_started_ms_;
            recording_pause_started_ms_ = 0;
            recording_pause_button_->setText(QStringLiteral("Пауза"));
            recording_pause_button_->setIcon(make_media_icon(MediaGlyph::pause));
            recording_pause_button_->setAccessibleName(QStringLiteral("Поставить запись на паузу"));
            status_title_->setText(QStringLiteral("Идёт запись"));
        }
    }

    if (FAILED(result)) {
        show_error(format_hresult(result));
    } else {
        clear_error();
        update_continuous_recording_status();
    }
    update_recording_controls();
}

void MainWindow::stop_continuous_recording() {
    const auto state = recording_session_.state();
    const bool can_finish =
        state == audio::RecordingSessionState::recording ||
        state == audio::RecordingSessionState::paused ||
        state == audio::RecordingSessionState::completed ||
        state == audio::RecordingSessionState::faulted;
    if (busy_ || !can_finish) {
        return;
    }

    recording_status_timer_->stop();
    const QString output_path = continuous_output_path_;
    set_physical_busy(true, QStringLiteral("Останавливаем запись и завершаем WAV…"));
    worker_pool_.start([this, output_path] {
        audio::RecordingReport report;
        const HRESULT result = recording_session_.stop(report);
        QMetaObject::invokeMethod(
            this,
            [this, result, report, output_path] {
                apply_continuous_recording_stop(result, report, output_path);
            },
            Qt::QueuedConnection);
    });
}

void MainWindow::apply_continuous_recording_stop(
    const HRESULT result,
    const audio::RecordingReport& report,
    const QString& output_path) {
    set_physical_busy(false);
    recording_pause_button_->setText(QStringLiteral("Пауза"));
    recording_pause_button_->setIcon(make_media_icon(MediaGlyph::pause));
    recording_pause_button_->setAccessibleName(QStringLiteral("Поставить запись на паузу"));

    if (FAILED(result)) {
        status_dot_->setStyleSheet(QStringLiteral(
            "background: #f05d72; border: 3px solid #f05d72; border-radius: 7px;"));
        status_title_->setText(QStringLiteral("Ошибка завершения записи"));
        status_detail_->setText(QStringLiteral(
            "WAV мог остаться незавершённым. Исходный файл не перезаписывался."));
        show_error(format_hresult(result));
        update_recording_controls();
        return;
    }

    clear_error();
    const std::uint64_t recorded_frames = report.file_format.block_align == 0
        ? 0
        : report.data_bytes / report.file_format.block_align;
    const bool has_audio_data = report.data_bytes != 0 && recorded_frames != 0;
    status_dot_->setStyleSheet(QStringLiteral(
        "background: %1; border: 3px solid %1; border-radius: 7px;")
        .arg(has_audio_data ? QStringLiteral("#38cf82") : QStringLiteral("#f0b64c")));
    status_title_->setText(has_audio_data
        ? QStringLiteral("Запись сохранена")
        : QStringLiteral("Запись остановлена, но источник молчал"));
    status_detail_->setText(QStringLiteral(
        "%1 Гц, %2 канала; записано %3 кадров, отброшено на паузе %4 кадров, %5 байт.\n%6")
        .arg(report.file_format.sample_rate)
        .arg(report.file_format.channels)
        .arg(recorded_frames)
        .arg(report.paused_frames)
        .arg(report.data_bytes)
        .arg(QDir::toNativeSeparators(output_path)));
    status_detail_->show();
    update_tray_appearance(
        QColor{has_audio_data ? QStringLiteral("#38cf82") : QStringLiteral("#f0b64c")},
        status_title_->text());
    continuous_output_path_.clear();
    update_recording_controls();
}

void MainWindow::update_continuous_recording_status() {
    const auto state = recording_session_.state();
    if (state == audio::RecordingSessionState::completed ||
        state == audio::RecordingSessionState::faulted) {
        recording_status_timer_->stop();
        stop_continuous_recording();
        return;
    }
    if (state != audio::RecordingSessionState::recording &&
        state != audio::RecordingSessionState::paused) {
        return;
    }

    qint64 paused_ms = recording_paused_total_ms_;
    if (state == audio::RecordingSessionState::paused) {
        paused_ms += recording_elapsed_.elapsed() - recording_pause_started_ms_;
    }
    const qint64 active_seconds =
        std::max<qint64>(0, recording_elapsed_.elapsed() - paused_ms) / 1'000;
    const QString elapsed = QStringLiteral("%1:%2:%3")
        .arg(active_seconds / 3'600, 2, 10, QLatin1Char('0'))
        .arg((active_seconds / 60) % 60, 2, 10, QLatin1Char('0'))
        .arg(active_seconds % 60, 2, 10, QLatin1Char('0'));
    status_detail_->setText(QStringLiteral("Записано %1. Файл: %2")
        .arg(elapsed, QDir::toNativeSeparators(continuous_output_path_)));
    status_detail_->show();
    update_tray_appearance(
        QColor{state == audio::RecordingSessionState::paused
            ? QStringLiteral("#f0b64c")
            : QStringLiteral("#f05d72")},
        state == audio::RecordingSessionState::paused
            ? QStringLiteral("запись на паузе")
            : QStringLiteral("идёт запись"));
}

void MainWindow::update_recording_controls() {
    const auto state = recording_session_.state();
    const bool recording = state == audio::RecordingSessionState::recording;
    const bool paused = state == audio::RecordingSessionState::paused;
    const bool active = recording || paused ||
        state == audio::RecordingSessionState::starting ||
        state == audio::RecordingSessionState::stopping;
    const bool has_endpoint = endpoint_combo_->count() != 0;

    endpoint_combo_->setEnabled(!busy_ && !active);
    enable_button_->setEnabled(!busy_ && !active && has_endpoint);
    recording_start_button_->setEnabled(!busy_ && !active && has_endpoint);
    recording_pause_button_->setEnabled(!busy_ && (recording || paused));
    recording_stop_button_->setEnabled(!busy_ && (recording || paused));
    sync_tray_actions();
}

void MainWindow::restart_spectrum_analyzer() {
    if (endpoint_combo_->currentIndex() < 0) {
        spectrum_analyzer_.stop();
        spectrum_endpoint_id_.clear();
        spectrum_widget_->set_levels({});
        return;
    }
    const QString endpoint_id = endpoint_combo_->currentData().toString();
    const QString spectrum_key = endpoint_id.isEmpty()
        ? QStringLiteral("default:%1").arg(default_endpoint_id_)
        : endpoint_id;
    if (spectrum_key == spectrum_endpoint_id_ && spectrum_analyzer_.running()) {
        return;
    }

    const HRESULT result = spectrum_analyzer_.start(
        endpoint_id.toStdWString(),
        audio::default_spectrum_band_count);
    if (FAILED(result)) {
        spectrum_endpoint_id_.clear();
        spectrum_widget_->set_levels({});
        return;
    }
    spectrum_endpoint_id_ = spectrum_key;
}

void MainWindow::update_spectrum() {
    if (FAILED(spectrum_analyzer_.get_snapshot(spectrum_snapshot_)) ||
        FAILED(spectrum_snapshot_.result)) {
        spectrum_widget_->set_levels({});
        return;
    }
    spectrum_widget_->set_levels(spectrum_snapshot_.levels);
}

void MainWindow::set_physical_busy(
    const bool busy,
    const QString& detail) {
    busy_ = busy;
    progress_->setVisible(busy);
    disable_button_->setEnabled(false);
    if (busy) {
        status_detail_->setText(detail);
        status_detail_->show();
        update_tray_appearance(QColor{QStringLiteral("#f0b64c")}, detail);
    }
    update_recording_controls();
}

void MainWindow::show_from_tray() {
    if (isMinimized()) {
        showNormal();
    } else {
        show();
    }
    raise();
    activateWindow();
}

void MainWindow::request_exit() {
    quit_requested_ = true;
    if (tray_icon_ != nullptr) {
        tray_icon_->hide();
    }
    QApplication::quit();
}

void MainWindow::sync_tray_actions() {
    if (tray_icon_ == nullptr) {
        return;
    }

    if constexpr (physical_loopback_mode) {
        tray_enable_action_->setEnabled(
            !busy_ && recording_start_button_->isEnabled());
        tray_disable_action_->setEnabled(false);
    } else {
        tray_enable_action_->setEnabled(!busy_ && enable_button_->isEnabled());
        tray_disable_action_->setEnabled(!busy_ && disable_button_->isEnabled());
    }
}

void MainWindow::update_tray_appearance(
    const QColor& color,
    const QString& summary) {
    if (tray_icon_ == nullptr) {
        return;
    }

    tray_icon_->setIcon(make_tray_icon(color));
    tray_icon_->setToolTip(QStringLiteral("Virtual Audio Device — %1").arg(summary));
    tray_status_action_->setText(QStringLiteral("Состояние: %1").arg(summary));
    sync_tray_actions();
}

void MainWindow::dispatch(const ipc::Command command) {
    if (busy_) {
        return;
    }

    set_busy(true, command);
    const ipc::Request request = ipc::make_request(command, next_request_id_++);
    worker_pool_.start([this, command, request] {
        const ipc::Client client{product::control_pipe_name.data()};
        const ipc::ClientResult result = client.transact(request, ipc_timeout_ms);

        QMetaObject::invokeMethod(
            this,
            [this, command, result] {
                apply_result(command, result);
            },
            Qt::QueuedConnection);
    });
}

void MainWindow::apply_result(
    const ipc::Command command,
    const ipc::ClientResult& result) {
    set_busy(false);

    if (FAILED(result.transport_result)) {
        show_transport_error(result.transport_result);
        return;
    }

    const auto state = static_cast<DeviceState>(result.response.device_state);
    apply_device_state(state);

    const auto status = static_cast<ipc::Status>(result.response.status);
    if (status == ipc::Status::ok) {
        clear_error();
    } else {
        show_protocol_error(result.response);
    }

    if (state == DeviceState::creating || state == DeviceState::stopping) {
        schedule_refresh();
    }

    if (command != ipc::Command::status && status == ipc::Status::ok) {
        QTimer::singleShot(250, this, [this] {
            if (!busy_) {
                dispatch(ipc::Command::status);
            }
        });
    }
}

void MainWindow::apply_device_state(const DeviceState state) {
    QString dot_color;
    switch (state) {
    case DeviceState::off:
        dot_color = QStringLiteral("#6f819b");
        status_title_->setText(QStringLiteral("Устройство выключено"));
        status_detail_->setText(QStringLiteral(
            "Virtual Headphones сейчас не создано. Служба готова принять команду включения."));
        enable_button_->setEnabled(!busy_);
        disable_button_->setEnabled(false);
        break;
    case DeviceState::creating:
        dot_color = QStringLiteral("#f0b64c");
        status_title_->setText(QStringLiteral("Устройство создаётся"));
        status_detail_->setText(QStringLiteral(
            "Windows выполняет PnP-инициализацию Virtual Headphones."));
        enable_button_->setEnabled(false);
        disable_button_->setEnabled(false);
        break;
    case DeviceState::active:
        dot_color = QStringLiteral("#38cf82");
        status_title_->setText(QStringLiteral("Устройство включено"));
        status_detail_->setText(QStringLiteral(
            "Virtual Headphones подтверждено Windows как активное устройство вывода звука."));
        enable_button_->setEnabled(false);
        disable_button_->setEnabled(!busy_);
        break;
    case DeviceState::stopping:
        dot_color = QStringLiteral("#f0b64c");
        status_title_->setText(QStringLiteral("Устройство отключается"));
        status_detail_->setText(QStringLiteral("Служба закрывает PnP handle и освобождает endpoint."));
        enable_button_->setEnabled(false);
        disable_button_->setEnabled(false);
        break;
    case DeviceState::faulted:
        dot_color = QStringLiteral("#f05d72");
        status_title_->setText(QStringLiteral("Ошибка устройства"));
        status_detail_->setText(QStringLiteral(
            "Последняя попытка создания завершилась ошибкой. Повторное включение выполнит безопасный retry."));
        enable_button_->setEnabled(!busy_);
        disable_button_->setEnabled(false);
        break;
    }

    status_dot_->setStyleSheet(QStringLiteral(
        "background: %1; border: 3px solid %1; border-radius: 7px;").arg(dot_color));
    update_tray_appearance(QColor{dot_color}, status_title_->text());
}

void MainWindow::show_transport_error(const HRESULT result) {
    status_dot_->setStyleSheet(QStringLiteral(
        "background: #f05d72; border: 3px solid #f05d72; border-radius: 7px;"));
    status_title_->setText(QStringLiteral("Служба недоступна"));
    status_detail_->setText(is_service_unavailable(result)
        ? QStringLiteral(
              "VirtualAudioService не установлена или не запущена. На текущем этапе это ожидаемое состояние.")
        : QStringLiteral("Не удалось связаться с локальной службой управления."));
    enable_button_->setEnabled(false);
    disable_button_->setEnabled(false);
    update_tray_appearance(
        QColor{QStringLiteral("#f05d72")},
        QStringLiteral("Служба недоступна"));
    show_error(format_hresult(result));
}

void MainWindow::show_protocol_error(const ipc::Response& response) {
    const auto status = static_cast<ipc::Status>(response.status);
    const auto native_error = static_cast<HRESULT>(response.native_error);
    QString message;
    switch (status) {
    case ipc::Status::invalid_request:
        message = QStringLiteral("Служба отклонила некорректный запрос IPC.");
        enable_button_->setEnabled(false);
        disable_button_->setEnabled(false);
        break;
    case ipc::Status::unsupported_version:
        message = QStringLiteral("Версия приложения несовместима с протоколом службы.");
        enable_button_->setEnabled(false);
        disable_button_->setEnabled(false);
        break;
    case ipc::Status::access_denied:
        message = QStringLiteral("Служба отклонила identity текущего пользователя.");
        enable_button_->setEnabled(false);
        disable_button_->setEnabled(false);
        break;
    case ipc::Status::device_error:
        if (native_error == errors::audio_endpoint_not_ready) {
            status_title_->setText(QStringLiteral("Аудиодрайвер не готов"));
            status_detail_->setText(QStringLiteral(
                "PnP-узел был создан, но Virtual Headphones не появилось среди активных устройств вывода. "
                "Нужен доверенно подписанный пакет WaveRT-драйвера; после его установки можно повторить включение."));
            message = QStringLiteral(
                "Virtual Headphones не создано: Windows не загрузила аудиодрайвер.");
            update_tray_appearance(
                QColor{QStringLiteral("#f05d72")},
                QStringLiteral("Аудиодрайвер не готов"));
        } else {
            message = QStringLiteral("Windows не смогла изменить состояние устройства.");
        }
        break;
    case ipc::Status::service_stopping:
        message = QStringLiteral("Служба завершает работу. Повторите запрос после её запуска.");
        enable_button_->setEnabled(false);
        disable_button_->setEnabled(false);
        break;
    case ipc::Status::transport_error:
        message = QStringLiteral("Служба сообщила об ошибке транспорта IPC.");
        enable_button_->setEnabled(false);
        disable_button_->setEnabled(false);
        break;
    case ipc::Status::ok:
        return;
    }

    if (FAILED(native_error)) {
        message += QStringLiteral("\n") + format_hresult(native_error);
    }
    show_error(message);
    sync_tray_actions();
}

void MainWindow::show_error(const QString& message) {
    error_label_->setText(message);
    error_label_->show();
}

void MainWindow::clear_error() {
    error_label_->clear();
    error_label_->hide();
}

void MainWindow::set_busy(const bool busy, const ipc::Command command) {
    busy_ = busy;
    progress_->setVisible(busy);

    if (busy) {
        enable_button_->setEnabled(false);
        disable_button_->setEnabled(false);
        status_detail_->setText(command_progress_text(command));
        update_tray_appearance(
            QColor{QStringLiteral("#f0b64c")},
            command_progress_text(command));
    }
    sync_tray_actions();
}

void MainWindow::schedule_refresh() {
    QTimer::singleShot(750, this, [this] {
        if (!busy_) {
            dispatch(ipc::Command::status);
        }
    });
}

}  // namespace vad::app
