#include "device_command_handler.hpp"

namespace vad::service {

DeviceCommandHandler::DeviceCommandHandler(SoftwareDevice& software_device) noexcept
    : software_device_(software_device) {}

void DeviceCommandHandler::set_cancellation_event(const HANDLE cancellation_event) noexcept {
    cancellation_event_ = cancellation_event;
}

ipc::Response DeviceCommandHandler::handle(const ipc::Request& request) noexcept {
    HRESULT result = S_OK;

    switch (static_cast<ipc::Command>(request.command)) {
    case ipc::Command::status:
        if (software_device_.state() == DeviceState::faulted) {
            result = software_device_.last_error();
        }
        break;
    case ipc::Command::enable:
        result = software_device_.start(15'000, cancellation_event_);
        break;
    case ipc::Command::disable:
        result = software_device_.stop();
        break;
    default:
        return ipc::make_response(
            request,
            ipc::Status::invalid_request,
            software_device_.state(),
            static_cast<std::int32_t>(HRESULT_FROM_WIN32(ERROR_INVALID_DATA)));
    }

    const bool service_is_stopping =
        cancellation_event_ != nullptr &&
        WaitForSingleObject(cancellation_event_, 0) == WAIT_OBJECT_0;

    ipc::Status status = ipc::Status::ok;
    if (service_is_stopping || HRESULT_CODE(result) == ERROR_CANCELLED) {
        status = ipc::Status::service_stopping;
    } else if (FAILED(result)) {
        status = ipc::Status::device_error;
    }

    return ipc::make_response(
        request,
        status,
        software_device_.state(),
        static_cast<std::int32_t>(result));
}

}  // namespace vad::service
