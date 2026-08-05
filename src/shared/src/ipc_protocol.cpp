#include <vad/ipc_protocol.hpp>

namespace vad::ipc {

Request make_request(const Command command, const std::uint64_t request_id) noexcept {
    Request request;
    request.request_id = request_id;
    request.command = static_cast<std::uint32_t>(command);
    return request;
}

Status validate_request(const Request& request) noexcept {
    if (request.magic != protocol_magic ||
        request.size != sizeof(Request) ||
        request.reserved != 0) {
        return Status::invalid_request;
    }

    if (request.version != protocol_version) {
        return Status::unsupported_version;
    }

    const auto command = static_cast<Command>(request.command);
    if (command != Command::status &&
        command != Command::enable &&
        command != Command::disable) {
        return Status::invalid_request;
    }

    return Status::ok;
}

Status validate_response(
    const Response& response,
    const std::uint64_t expected_request_id) noexcept {
    if (response.magic != protocol_magic ||
        response.size != sizeof(Response) ||
        response.request_id != expected_request_id ||
        response.reserved != 0) {
        return Status::invalid_request;
    }

    if (response.version != protocol_version) {
        return Status::unsupported_version;
    }

    if (response.status > static_cast<std::uint32_t>(Status::transport_error) ||
        response.device_state > static_cast<std::uint32_t>(DeviceState::faulted)) {
        return Status::invalid_request;
    }

    return Status::ok;
}

Response make_response(
    const Request& request,
    const Status status,
    const DeviceState device_state,
    const std::int32_t native_error) noexcept {
    Response response;
    response.request_id = request.request_id;
    response.status = static_cast<std::uint32_t>(status);
    response.device_state = static_cast<std::uint32_t>(device_state);
    response.native_error = native_error;
    return response;
}

}  // namespace vad::ipc
