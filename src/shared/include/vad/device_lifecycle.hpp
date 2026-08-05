#pragma once

#include <cstdint>
#include <string_view>

namespace vad {

enum class DeviceState : std::uint32_t {
    off,
    creating,
    active,
    stopping,
    faulted,
};

enum class DeviceEvent {
    start_requested,
    creation_succeeded,
    creation_failed,
    stop_requested,
    removal_completed,
    fault_reset,
};

class DeviceLifecycle final {
public:
    [[nodiscard]] DeviceState state() const noexcept;
    [[nodiscard]] bool apply(DeviceEvent event) noexcept;

private:
    DeviceState state_{DeviceState::off};
};

[[nodiscard]] std::wstring_view state_name(DeviceState state) noexcept;

}  // namespace vad
