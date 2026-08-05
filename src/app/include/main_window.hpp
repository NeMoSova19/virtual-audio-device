#pragma once

#include <cstdint>

#include <QtCore/QString>
#include <QtCore/QThreadPool>
#include <QtWidgets/QWidget>

#include <vad/ipc_client.hpp>

class QLabel;
class QPushButton;
class QProgressBar;
class QToolButton;

namespace vad::app {

class MainWindow final : public QWidget {
public:
    explicit MainWindow(bool auto_refresh, QWidget* parent = nullptr);
    ~MainWindow() override;

private:
    void build_interface();
    void dispatch(ipc::Command command);
    void apply_result(ipc::Command command, const ipc::ClientResult& result);
    void apply_device_state(DeviceState state);
    void show_transport_error(HRESULT result);
    void show_protocol_error(const ipc::Response& response);
    void show_error(const QString& message);
    void clear_error();
    void set_busy(bool busy, ipc::Command command = ipc::Command::status);
    void schedule_refresh();

    QThreadPool worker_pool_;
    std::uint64_t next_request_id_{1};
    bool busy_{false};

    QLabel* status_dot_{nullptr};
    QLabel* status_title_{nullptr};
    QLabel* status_detail_{nullptr};
    QLabel* error_label_{nullptr};
    QPushButton* enable_button_{nullptr};
    QPushButton* disable_button_{nullptr};
    QToolButton* refresh_button_{nullptr};
    QProgressBar* progress_{nullptr};
};

}  // namespace vad::app
