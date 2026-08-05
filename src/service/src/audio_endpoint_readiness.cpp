#include "audio_endpoint_readiness.hpp"

#include <mmdeviceapi.h>
#include <propvarutil.h>
#include <functiondiscoverykeys_devpkey.h>
#include <wrl/client.h>

#include <algorithm>

#include <vad/errors.hpp>

namespace vad::service {
namespace {

constexpr DWORD endpoint_poll_interval_ms = 250;

bool endpoint_name_contains(
    const PCWSTR endpoint_name,
    const PCWSTR expected_name) noexcept {
    if (endpoint_name == nullptr || expected_name == nullptr) {
        return false;
    }

    return FindStringOrdinal(
               FIND_FROMSTART,
               endpoint_name,
               -1,
               expected_name,
               -1,
               TRUE) >= 0;
}

}  // namespace

HRESULT AudioEndpointReadiness::wait_for_active_render_endpoint(
    const PCWSTR expected_name,
    const DWORD timeout_ms,
    const HANDLE cancellation_event) const noexcept {
    if (expected_name == nullptr || expected_name[0] == L'\0') {
        return E_INVALIDARG;
    }

    const HRESULT initialize_result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool uninitialize_com = SUCCEEDED(initialize_result);
    if (FAILED(initialize_result) && initialize_result != RPC_E_CHANGED_MODE) {
        return initialize_result;
    }

    const ULONGLONG started_at = GetTickCount64();
    HRESULT result = errors::audio_endpoint_not_ready;

    for (;;) {
        bool is_present = false;
        result = active_render_endpoint_is_present(expected_name, is_present);
        if (FAILED(result) || is_present) {
            if (SUCCEEDED(result) && is_present) {
                result = S_OK;
            }
            break;
        }

        DWORD wait_ms = endpoint_poll_interval_ms;
        if (timeout_ms != INFINITE) {
            const ULONGLONG elapsed = GetTickCount64() - started_at;
            if (elapsed >= timeout_ms) {
                result = errors::audio_endpoint_not_ready;
                break;
            }

            wait_ms = std::min(
                endpoint_poll_interval_ms,
                timeout_ms - static_cast<DWORD>(elapsed));
        }

        if (cancellation_event == nullptr) {
            Sleep(wait_ms);
            continue;
        }

        const DWORD wait_result = WaitForSingleObject(cancellation_event, wait_ms);
        if (wait_result == WAIT_OBJECT_0) {
            result = HRESULT_FROM_WIN32(ERROR_CANCELLED);
            break;
        }
        if (wait_result == WAIT_FAILED) {
            result = HRESULT_FROM_WIN32(GetLastError());
            break;
        }
    }

    if (uninitialize_com) {
        CoUninitialize();
    }
    return result;
}

HRESULT AudioEndpointReadiness::active_render_endpoint_is_present(
    const PCWSTR expected_name,
    bool& is_present) noexcept {
    is_present = false;

    Microsoft::WRL::ComPtr<IMMDeviceEnumerator> enumerator;
    HRESULT result = CoCreateInstance(
        __uuidof(MMDeviceEnumerator),
        nullptr,
        CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(&enumerator));
    if (FAILED(result)) {
        return result;
    }

    Microsoft::WRL::ComPtr<IMMDeviceCollection> endpoints;
    result = enumerator->EnumAudioEndpoints(
        eRender,
        DEVICE_STATE_ACTIVE,
        &endpoints);
    if (FAILED(result)) {
        return result;
    }

    UINT endpoint_count = 0;
    result = endpoints->GetCount(&endpoint_count);
    if (FAILED(result)) {
        return result;
    }

    for (UINT index = 0; index < endpoint_count; ++index) {
        Microsoft::WRL::ComPtr<IMMDevice> endpoint;
        result = endpoints->Item(index, &endpoint);
        if (FAILED(result)) {
            return result;
        }

        Microsoft::WRL::ComPtr<IPropertyStore> properties;
        result = endpoint->OpenPropertyStore(STGM_READ, &properties);
        if (FAILED(result)) {
            return result;
        }

        PROPVARIANT friendly_name{};
        PropVariantInit(&friendly_name);
        result = properties->GetValue(PKEY_Device_FriendlyName, &friendly_name);
        if (SUCCEEDED(result) &&
            friendly_name.vt == VT_LPWSTR &&
            endpoint_name_contains(friendly_name.pwszVal, expected_name)) {
            is_present = true;
        }
        PropVariantClear(&friendly_name);

        if (FAILED(result) || is_present) {
            return result;
        }
    }

    return S_OK;
}

}  // namespace vad::service
