#pragma once

#include <string_view>

namespace vad::product {

inline constexpr std::wstring_view service_name{L"VirtualAudioService"};
inline constexpr std::wstring_view service_display_name{L"Virtual Audio Device Service"};
inline constexpr std::wstring_view enumerator_name{L"VirtualAudioDevice"};
inline constexpr std::wstring_view parent_device_instance{L"HTREE\\ROOT\\0"};
inline constexpr std::wstring_view software_device_instance{L"VirtualHeadphones"};
inline constexpr std::wstring_view device_description{L"Virtual Headphones"};
inline constexpr std::wstring_view control_pipe_name{L"\\\\.\\pipe\\VirtualAudioDevice.Control.v1"};

// MULTI_SZ values require an additional NUL terminator. The explicit \0 plus
// the string literal terminator form the required double-NUL ending.
inline constexpr wchar_t hardware_ids[] = L"ROOT\\VirtualAudioDevice\0";
inline constexpr wchar_t compatible_ids[] = L"ROOT\\VirtualAudioDevice\0";

static_assert(hardware_ids[(sizeof(hardware_ids) / sizeof(wchar_t)) - 1] == L'\0');
static_assert(hardware_ids[(sizeof(hardware_ids) / sizeof(wchar_t)) - 2] == L'\0');
static_assert(compatible_ids[(sizeof(compatible_ids) / sizeof(wchar_t)) - 1] == L'\0');
static_assert(compatible_ids[(sizeof(compatible_ids) / sizeof(wchar_t)) - 2] == L'\0');

}  // namespace vad::product
