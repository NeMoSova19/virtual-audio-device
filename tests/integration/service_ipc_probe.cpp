#include <Windows.h>

#include <cstdint>
#include <iomanip>
#include <iostream>
#include <string_view>

#include <vad/device_lifecycle.hpp>
#include <vad/ipc_client.hpp>
#include <vad/product.hpp>

namespace {

constexpr int usage_error = 64;
constexpr int safety_error = 65;
constexpr int transport_error = 2;
constexpr int protocol_error = 3;

std::wstring_view status_name(const vad::ipc::Status status) noexcept {
    switch (status) {
    case vad::ipc::Status::ok:
        return L"ok";
    case vad::ipc::Status::invalid_request:
        return L"invalid_request";
    case vad::ipc::Status::unsupported_version:
        return L"unsupported_version";
    case vad::ipc::Status::access_denied:
        return L"access_denied";
    case vad::ipc::Status::device_error:
        return L"device_error";
    case vad::ipc::Status::service_stopping:
        return L"service_stopping";
    case vad::ipc::Status::transport_error:
        return L"transport_error";
    }

    return L"unknown";
}

void print_hresult(const wchar_t* const name, const HRESULT result) {
    std::wcout
        << name
        << L"=0x"
        << std::uppercase
        << std::hex
        << std::setfill(L'0')
        << std::setw(8)
        << static_cast<std::uint32_t>(result)
        << std::dec
        << L'\n';
}

void print_usage() {
    std::wcerr
        << L"Usage: ServiceIpcProbe [status|enable|disable] [--allow-pnp-change]\n"
        << L"The enable and disable commands require --allow-pnp-change.\n";
}

}  // namespace

int wmain(const int argc, wchar_t* const argv[]) {
    vad::ipc::Command command = vad::ipc::Command::status;
    bool allow_pnp_change = false;

    if (argc > 3) {
        print_usage();
        return usage_error;
    }

    for (int index = 1; index < argc; ++index) {
        const std::wstring_view argument{argv[index]};
        if (argument == L"status") {
            command = vad::ipc::Command::status;
        } else if (argument == L"enable") {
            command = vad::ipc::Command::enable;
        } else if (argument == L"disable") {
            command = vad::ipc::Command::disable;
        } else if (argument == L"--allow-pnp-change") {
            allow_pnp_change = true;
        } else {
            print_usage();
            return usage_error;
        }
    }

    if (command != vad::ipc::Command::status && !allow_pnp_change) {
        std::wcerr << L"Refusing a PnP-changing command without --allow-pnp-change.\n";
        return safety_error;
    }

    const std::uint64_t request_id =
        (GetTickCount64() << 16) ^ static_cast<std::uint64_t>(GetCurrentProcessId());
    const vad::ipc::Request request = vad::ipc::make_request(command, request_id);
    const vad::ipc::Client client{vad::product::control_pipe_name.data()};
    const vad::ipc::ClientResult result = client.transact(request, 5'000);

    print_hresult(L"transport_hresult", result.transport_result);
    if (FAILED(result.transport_result)) {
        return transport_error;
    }

    const auto status = static_cast<vad::ipc::Status>(result.response.status);
    const auto state = static_cast<vad::DeviceState>(result.response.device_state);
    std::wcout << L"request_id=" << result.response.request_id << L'\n';
    std::wcout << L"protocol_status=" << status_name(status) << L'\n';
    std::wcout << L"device_state=" << vad::state_name(state) << L'\n';
    print_hresult(L"native_hresult", static_cast<HRESULT>(result.response.native_error));

    return status == vad::ipc::Status::ok ? 0 : protocol_error;
}
