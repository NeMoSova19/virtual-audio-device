#pragma once

#include <cstdint>
#include <type_traits>

#include <vad/device_lifecycle.hpp>

namespace vad::ipc {

inline constexpr std::uint32_t protocol_magic = 0x31444156;  // "VAD1"
inline constexpr std::uint16_t protocol_version = 1;
inline constexpr std::uint16_t request_size = 24;
inline constexpr std::uint16_t response_size = 32;

enum class Command : std::uint32_t {
    status = 1,
    enable = 2,
    disable = 3,
};

enum class Status : std::uint32_t {
    ok = 0,
    invalid_request = 1,
    unsupported_version = 2,
    access_denied = 3,
    device_error = 4,
    service_stopping = 5,
    transport_error = 6,
};

struct Request final {
    std::uint32_t magic{protocol_magic};
    std::uint16_t version{protocol_version};
    std::uint16_t size{request_size};
    std::uint64_t request_id{0};
    std::uint32_t command{static_cast<std::uint32_t>(Command::status)};
    std::uint32_t reserved{0};
};

struct Response final {
    std::uint32_t magic{protocol_magic};
    std::uint16_t version{protocol_version};
    std::uint16_t size{response_size};
    std::uint64_t request_id{0};
    std::uint32_t status{static_cast<std::uint32_t>(Status::ok)};
    std::uint32_t device_state{static_cast<std::uint32_t>(DeviceState::off)};
    std::int32_t native_error{0};
    std::uint32_t reserved{0};
};

static_assert(sizeof(Request) == request_size);
static_assert(sizeof(Response) == response_size);
static_assert(std::is_trivially_copyable_v<Request>);
static_assert(std::is_trivially_copyable_v<Response>);

[[nodiscard]] Request make_request(Command command, std::uint64_t request_id) noexcept;
[[nodiscard]] Status validate_request(const Request& request) noexcept;
[[nodiscard]] Status validate_response(
    const Response& response,
    std::uint64_t expected_request_id) noexcept;
[[nodiscard]] Response make_response(
    const Request& request,
    Status status,
    DeviceState device_state,
    std::int32_t native_error = 0) noexcept;

}  // namespace vad::ipc
