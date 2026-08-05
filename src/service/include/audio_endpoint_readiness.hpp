#pragma once

#include <Windows.h>

namespace vad::service {

class AudioEndpointReadiness final {
public:
    [[nodiscard]] HRESULT wait_for_active_render_endpoint(
        PCWSTR expected_name,
        DWORD timeout_ms,
        HANDLE cancellation_event = nullptr) const noexcept;

private:
    [[nodiscard]] static HRESULT active_render_endpoint_is_present(
        PCWSTR expected_name,
        bool& is_present) noexcept;
};

}  // namespace vad::service
