#include <Windows.h>

#include <cstdint>
#include <iostream>
#include <string>

#include <vad/ipc_client.hpp>
#include <vad/errors.hpp>
#include <vad/ipc_protocol.hpp>

#include "named_pipe_server.hpp"

namespace {

int ipc_failures = 0;

void expect(const bool condition, const wchar_t* const scenario) {
    if (!condition) {
        std::wcerr << L"FAIL: " << scenario << L'\n';
        ++ipc_failures;
    }
}

class FakeHandler final : public vad::service::RequestHandler {
public:
    vad::ipc::Response handle(const vad::ipc::Request& request) noexcept override {
        ++call_count;
        return vad::ipc::make_response(
            request,
            vad::ipc::Status::ok,
            vad::DeviceState::active);
    }

    int call_count{0};
};

void protocol_validation() {
    const auto request = vad::ipc::make_request(vad::ipc::Command::enable, 42);
    expect(
        vad::ipc::validate_request(request) == vad::ipc::Status::ok,
        L"valid request accepted");

    auto wrong_version = request;
    ++wrong_version.version;
    expect(
        vad::ipc::validate_request(wrong_version) == vad::ipc::Status::unsupported_version,
        L"unsupported protocol version rejected");

    auto invalid_command = request;
    invalid_command.command = 999;
    expect(
        vad::ipc::validate_request(invalid_command) == vad::ipc::Status::invalid_request,
        L"unknown command rejected");

    auto invalid_size = request;
    --invalid_size.size;
    expect(
        vad::ipc::validate_request(invalid_size) == vad::ipc::Status::invalid_request,
        L"incorrect request size rejected");

    const auto response = vad::ipc::make_response(
        request,
        vad::ipc::Status::ok,
        vad::DeviceState::active);
    expect(
        vad::ipc::validate_response(response, request.request_id) == vad::ipc::Status::ok,
        L"valid response accepted");
    expect(
        vad::ipc::validate_response(response, request.request_id + 1) ==
            vad::ipc::Status::invalid_request,
        L"response correlation mismatch rejected");

    const auto endpoint_error_response = vad::ipc::make_response(
        request,
        vad::ipc::Status::device_error,
        vad::DeviceState::faulted,
        static_cast<std::int32_t>(vad::errors::audio_endpoint_not_ready));
    expect(
        static_cast<HRESULT>(endpoint_error_response.native_error) ==
            vad::errors::audio_endpoint_not_ready,
        L"customer endpoint readiness HRESULT preserved by IPC");

    auto invalid_status = response;
    invalid_status.status = 999;
    expect(
        vad::ipc::validate_response(invalid_status, request.request_id) ==
            vad::ipc::Status::invalid_request,
        L"unknown response status rejected");

    auto invalid_state = response;
    invalid_state.device_state = 999;
    expect(
        vad::ipc::validate_response(invalid_state, request.request_id) ==
            vad::ipc::Status::invalid_request,
        L"unknown response device state rejected");

    const vad::ipc::Client invalid_client{nullptr};
    expect(
        invalid_client.transact(request).transport_result == E_INVALIDARG,
        L"null pipe name rejected");
}

void named_pipe_round_trip() {
    const std::wstring pipe_name =
        L"\\\\.\\pipe\\VirtualAudioDevice.Tests." + std::to_wstring(GetCurrentProcessId());

    FakeHandler handler;
    vad::service::NamedPipeServer server{pipe_name.c_str()};
    const HRESULT server_result = server.start(handler);
    expect(SUCCEEDED(server_result), L"named pipe server started");
    if (FAILED(server_result)) {
        return;
    }

    vad::ipc::Client client{pipe_name.c_str()};
    const auto request = vad::ipc::make_request(vad::ipc::Command::status, 1001);
    const auto result = client.transact(request);
    expect(SUCCEEDED(result.transport_result), L"named pipe request completed");
    expect(
        result.response.status == static_cast<std::uint32_t>(vad::ipc::Status::ok),
        L"named pipe response status is ok");
    expect(
        result.response.device_state == static_cast<std::uint32_t>(vad::DeviceState::active),
        L"named pipe response carries device state");
    expect(handler.call_count == 1, L"authorized request reached handler once");

    auto wrong_version = vad::ipc::make_request(vad::ipc::Command::status, 1002);
    ++wrong_version.version;
    const auto version_result = client.transact(wrong_version);
    expect(SUCCEEDED(version_result.transport_result), L"version error response transported");
    expect(
        version_result.response.status ==
            static_cast<std::uint32_t>(vad::ipc::Status::unsupported_version),
        L"server reports unsupported version");
    expect(handler.call_count == 1, L"invalid request did not reach handler");

    server.stop();
    expect(!server.running(), L"named pipe server stopped");
}

}  // namespace

int run_ipc_tests() {
    protocol_validation();
    named_pipe_round_trip();
    return ipc_failures;
}
