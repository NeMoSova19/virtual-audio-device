#pragma once

#include <Windows.h>
#include <swdevice.h>

#include <mutex>
#include <string>

#include <vad/device_lifecycle.hpp>

#include "audio_endpoint_readiness.hpp"

namespace vad::service {

class SoftwareDevice final {
public:
    SoftwareDevice() noexcept;
    ~SoftwareDevice();

    SoftwareDevice(const SoftwareDevice&) = delete;
    SoftwareDevice& operator=(const SoftwareDevice&) = delete;

    [[nodiscard]] HRESULT start(
        DWORD timeout_ms = 15'000,
        HANDLE cancellation_event = nullptr) noexcept;
    [[nodiscard]] HRESULT stop() noexcept;
    [[nodiscard]] DeviceState state() const noexcept;
    [[nodiscard]] HRESULT last_error() const noexcept;
    [[nodiscard]] std::wstring device_instance_id() const;

private:
    static void WINAPI creation_callback(
        HSWDEVICE device,
        HRESULT create_result,
        void* context,
        PCWSTR device_instance_id) noexcept;

    void on_created(
        HSWDEVICE device,
        HRESULT create_result,
        PCWSTR device_instance_id) noexcept;

    mutable std::mutex mutex_;
    DeviceLifecycle lifecycle_;
    HANDLE creation_event_{nullptr};
    HSWDEVICE device_{nullptr};
    HRESULT create_result_{E_PENDING};
    HRESULT last_error_{S_OK};
    std::wstring device_instance_id_;
    AudioEndpointReadiness endpoint_readiness_;
};

}  // namespace vad::service
