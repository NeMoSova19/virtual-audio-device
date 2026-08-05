#pragma once

#include <Windows.h>

#include "named_pipe_server.hpp"
#include "software_device.hpp"

namespace vad::service {

class DeviceCommandHandler final : public RequestHandler {
public:
    explicit DeviceCommandHandler(SoftwareDevice& software_device) noexcept;

    void set_cancellation_event(HANDLE cancellation_event) noexcept;
    [[nodiscard]] ipc::Response handle(const ipc::Request& request) noexcept override;

private:
    SoftwareDevice& software_device_;
    HANDLE cancellation_event_{nullptr};
};

}  // namespace vad::service
