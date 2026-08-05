#include <vad/device_lifecycle.hpp>

namespace vad {

DeviceState DeviceLifecycle::state() const noexcept {
    return state_;
}

bool DeviceLifecycle::apply(const DeviceEvent event) noexcept {
    switch (state_) {
    case DeviceState::off:
        if (event == DeviceEvent::start_requested) {
            state_ = DeviceState::creating;
            return true;
        }
        break;

    case DeviceState::creating:
        if (event == DeviceEvent::creation_succeeded) {
            state_ = DeviceState::active;
            return true;
        }
        if (event == DeviceEvent::creation_failed) {
            state_ = DeviceState::faulted;
            return true;
        }
        if (event == DeviceEvent::stop_requested) {
            state_ = DeviceState::stopping;
            return true;
        }
        break;

    case DeviceState::active:
        if (event == DeviceEvent::stop_requested) {
            state_ = DeviceState::stopping;
            return true;
        }
        break;

    case DeviceState::stopping:
        if (event == DeviceEvent::removal_completed) {
            state_ = DeviceState::off;
            return true;
        }
        break;

    case DeviceState::faulted:
        if (event == DeviceEvent::fault_reset) {
            state_ = DeviceState::off;
            return true;
        }
        if (event == DeviceEvent::stop_requested) {
            state_ = DeviceState::stopping;
            return true;
        }
        break;
    }

    return false;
}

std::wstring_view state_name(const DeviceState state) noexcept {
    switch (state) {
    case DeviceState::off:
        return L"off";
    case DeviceState::creating:
        return L"creating";
    case DeviceState::active:
        return L"active";
    case DeviceState::stopping:
        return L"stopping";
    case DeviceState::faulted:
        return L"faulted";
    }

    return L"unknown";
}

}  // namespace vad
