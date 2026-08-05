#pragma once

#include <Windows.h>

namespace vad::errors {

// Bit 29 marks this as a customer HRESULT. It can travel through the fixed IPC
// response without colliding with Win32, Core Audio or DirectShow errors.
inline constexpr HRESULT audio_endpoint_not_ready =
    static_cast<HRESULT>(0xA0040201UL);

}  // namespace vad::errors
