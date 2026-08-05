#include "software_device.hpp"

#include <vad/errors.hpp>
#include <vad/product.hpp>

namespace vad::service {

SoftwareDevice::SoftwareDevice() noexcept
    : creation_event_(CreateEventW(nullptr, TRUE, FALSE, nullptr)) {}

SoftwareDevice::~SoftwareDevice() {
    static_cast<void>(stop());

    if (creation_event_ != nullptr) {
        CloseHandle(creation_event_);
        creation_event_ = nullptr;
    }
}

HRESULT SoftwareDevice::start(
    const DWORD timeout_ms,
    const HANDLE cancellation_event) noexcept {
    const ULONGLONG started_at = GetTickCount64();

    {
        const std::scoped_lock lock{mutex_};

        if (lifecycle_.state() == DeviceState::active) {
            return S_FALSE;
        }

        if (lifecycle_.state() == DeviceState::faulted) {
            static_cast<void>(lifecycle_.apply(DeviceEvent::fault_reset));
        }

        if (creation_event_ == nullptr) {
            return HRESULT_FROM_WIN32(ERROR_NOT_ENOUGH_MEMORY);
        }

        if (!lifecycle_.apply(DeviceEvent::start_requested)) {
            return HRESULT_FROM_WIN32(ERROR_INVALID_STATE);
        }

        ResetEvent(creation_event_);
        create_result_ = E_PENDING;
        last_error_ = S_OK;
        device_instance_id_.clear();
    }

    SW_DEVICE_CREATE_INFO create_info{};
    create_info.cbSize = sizeof(create_info);
    create_info.pszInstanceId = product::software_device_instance.data();
    create_info.pszzHardwareIds = product::hardware_ids;
    create_info.pszzCompatibleIds = product::compatible_ids;
    create_info.CapabilityFlags =
        SWDeviceCapabilitiesRemovable |
        SWDeviceCapabilitiesSilentInstall |
        SWDeviceCapabilitiesDriverRequired;
    create_info.pszDeviceDescription = product::device_description.data();

    HSWDEVICE created_device = nullptr;
    const HRESULT start_result = SwDeviceCreate(
        product::enumerator_name.data(),
        product::parent_device_instance.data(),
        &create_info,
        0,
        nullptr,
        &SoftwareDevice::creation_callback,
        this,
        &created_device);

    if (FAILED(start_result)) {
        const std::scoped_lock lock{mutex_};
        create_result_ = start_result;
        last_error_ = start_result;
        static_cast<void>(lifecycle_.apply(DeviceEvent::creation_failed));
        return start_result;
    }

    {
        const std::scoped_lock lock{mutex_};
        if (device_ == nullptr) {
            device_ = created_device;
        }
    }

    const HANDLE wait_handles[] = {creation_event_, cancellation_event};
    const DWORD wait_count = cancellation_event == nullptr ? 1 : 2;
    const DWORD wait_result = WaitForMultipleObjects(
        wait_count,
        wait_handles,
        FALSE,
        timeout_ms);
    if (wait_result == WAIT_OBJECT_0) {
        HRESULT completed_result = E_FAIL;
        HSWDEVICE failed_device = nullptr;
        {
            const std::scoped_lock lock{mutex_};
            completed_result = create_result_;
            if (FAILED(completed_result)) {
                last_error_ = completed_result;
                if (lifecycle_.state() == DeviceState::creating) {
                    static_cast<void>(lifecycle_.apply(DeviceEvent::creation_failed));
                }
                failed_device = device_;
                device_ = nullptr;
                device_instance_id_.clear();
            }
        }

        if (failed_device != nullptr) {
            SwDeviceClose(failed_device);
        }
        if (FAILED(completed_result)) {
            return completed_result;
        }

        DWORD remaining_timeout_ms = 0;
        if (timeout_ms == INFINITE) {
            remaining_timeout_ms = INFINITE;
        } else {
            const ULONGLONG elapsed = GetTickCount64() - started_at;
            if (elapsed < timeout_ms) {
                remaining_timeout_ms = timeout_ms - static_cast<DWORD>(elapsed);
            }
        }

        const HRESULT endpoint_result = remaining_timeout_ms == 0
            ? errors::audio_endpoint_not_ready
            : endpoint_readiness_.wait_for_active_render_endpoint(
                  product::device_description.data(),
                  remaining_timeout_ms,
                  cancellation_event);

        if (HRESULT_CODE(endpoint_result) == ERROR_CANCELLED) {
            static_cast<void>(stop());
            return endpoint_result;
        }

        HRESULT final_result = endpoint_result;
        HSWDEVICE unready_device = nullptr;
        {
            const std::scoped_lock lock{mutex_};
            create_result_ = endpoint_result;
            if (SUCCEEDED(endpoint_result)) {
                if (lifecycle_.apply(DeviceEvent::creation_succeeded)) {
                    last_error_ = S_OK;
                } else {
                    final_result = HRESULT_FROM_WIN32(ERROR_INVALID_STATE);
                    create_result_ = final_result;
                    last_error_ = final_result;
                    unready_device = device_;
                    device_ = nullptr;
                    device_instance_id_.clear();
                }
            } else {
                last_error_ = endpoint_result;
                if (lifecycle_.state() == DeviceState::creating) {
                    static_cast<void>(lifecycle_.apply(DeviceEvent::creation_failed));
                }
                unready_device = device_;
                device_ = nullptr;
                device_instance_id_.clear();
            }
        }

        if (unready_device != nullptr) {
            SwDeviceClose(unready_device);
        }
        return final_result;
    }

    HRESULT wait_error = E_FAIL;
    if (wait_result == WAIT_OBJECT_0 + 1) {
        wait_error = HRESULT_FROM_WIN32(ERROR_CANCELLED);
    } else if (wait_result == WAIT_TIMEOUT) {
        wait_error = HRESULT_FROM_WIN32(ERROR_TIMEOUT);
    } else {
        wait_error = HRESULT_FROM_WIN32(GetLastError());
    }

    static_cast<void>(stop());
    return wait_error;
}

HRESULT SoftwareDevice::stop() noexcept {
    HSWDEVICE device_to_close = nullptr;

    {
        const std::scoped_lock lock{mutex_};
        const DeviceState current_state = lifecycle_.state();
        if (current_state == DeviceState::off) {
            return S_FALSE;
        }

        if (current_state != DeviceState::stopping &&
            !lifecycle_.apply(DeviceEvent::stop_requested)) {
            return HRESULT_FROM_WIN32(ERROR_INVALID_STATE);
        }

        device_to_close = device_;
        device_ = nullptr;
    }

    if (device_to_close != nullptr) {
        SwDeviceClose(device_to_close);
    }

    {
        const std::scoped_lock lock{mutex_};
        device_instance_id_.clear();
        create_result_ = E_PENDING;
        last_error_ = S_OK;
        if (!lifecycle_.apply(DeviceEvent::removal_completed)) {
            return HRESULT_FROM_WIN32(ERROR_INVALID_STATE);
        }
    }

    return S_OK;
}

DeviceState SoftwareDevice::state() const noexcept {
    const std::scoped_lock lock{mutex_};
    return lifecycle_.state();
}

HRESULT SoftwareDevice::last_error() const noexcept {
    const std::scoped_lock lock{mutex_};
    return last_error_;
}

std::wstring SoftwareDevice::device_instance_id() const {
    const std::scoped_lock lock{mutex_};
    return device_instance_id_;
}

void WINAPI SoftwareDevice::creation_callback(
    const HSWDEVICE device,
    const HRESULT create_result,
    void* const context,
    const PCWSTR device_instance_id) noexcept {
    if (context != nullptr) {
        static_cast<SoftwareDevice*>(context)->on_created(
            device,
            create_result,
            device_instance_id);
    }
}

void SoftwareDevice::on_created(
    const HSWDEVICE device,
    const HRESULT create_result,
    const PCWSTR device_instance_id) noexcept {
    UNREFERENCED_PARAMETER(device);
    const std::scoped_lock lock{mutex_};

    if (lifecycle_.state() != DeviceState::creating) {
        SetEvent(creation_event_);
        return;
    }

    create_result_ = create_result;
    if (device_instance_id != nullptr) {
        try {
            device_instance_id_ = device_instance_id;
        } catch (...) {
            create_result_ = E_OUTOFMEMORY;
            device_instance_id_.clear();
        }
    }

    SetEvent(creation_event_);
}

}  // namespace vad::service
