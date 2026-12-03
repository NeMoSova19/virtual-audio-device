#include <vad/ipc_client.hpp>

namespace vad::ipc {
namespace {

HRESULT complete_overlapped(
    const HANDLE file,
    OVERLAPPED& overlapped,
    const DWORD timeout_ms,
    DWORD& transferred) noexcept {
    const DWORD wait_result = WaitForSingleObject(overlapped.hEvent, timeout_ms);
    if (wait_result != WAIT_OBJECT_0) {
        const DWORD wait_error = wait_result == WAIT_FAILED
            ? GetLastError()
            : ERROR_GEN_FAILURE;
        CancelIoEx(file, &overlapped);
        static_cast<void>(GetOverlappedResult(file, &overlapped, &transferred, TRUE));
        return wait_result == WAIT_TIMEOUT
            ? HRESULT_FROM_WIN32(ERROR_TIMEOUT)
            : HRESULT_FROM_WIN32(wait_error);
    }

    if (!GetOverlappedResult(file, &overlapped, &transferred, FALSE)) {
        return HRESULT_FROM_WIN32(GetLastError());
    }

    return S_OK;
}

HRESULT write_request(
    const HANDLE pipe,
    const Request& request,
    const DWORD timeout_ms) noexcept {
    OVERLAPPED overlapped{};
    overlapped.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (overlapped.hEvent == nullptr) {
        return HRESULT_FROM_WIN32(GetLastError());
    }

    DWORD transferred = 0;
    const BOOL started = WriteFile(
        pipe,
        &request,
        sizeof(request),
        &transferred,
        &overlapped);

    HRESULT result = S_OK;
    if (!started) {
        const DWORD error = GetLastError();
        result = error == ERROR_IO_PENDING
            ? complete_overlapped(pipe, overlapped, timeout_ms, transferred)
            : HRESULT_FROM_WIN32(error);
    }

    CloseHandle(overlapped.hEvent);
    if (SUCCEEDED(result) && transferred != sizeof(request)) {
        return HRESULT_FROM_WIN32(ERROR_WRITE_FAULT);
    }

    return result;
}

HRESULT read_response(
    const HANDLE pipe,
    Response& response,
    const DWORD timeout_ms) noexcept {
    OVERLAPPED overlapped{};
    overlapped.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (overlapped.hEvent == nullptr) {
        return HRESULT_FROM_WIN32(GetLastError());
    }

    DWORD transferred = 0;
    const BOOL started = ReadFile(
        pipe,
        &response,
        sizeof(response),
        &transferred,
        &overlapped);

    HRESULT result = S_OK;
    if (!started) {
        const DWORD error = GetLastError();
        result = error == ERROR_IO_PENDING
            ? complete_overlapped(pipe, overlapped, timeout_ms, transferred)
            : HRESULT_FROM_WIN32(error);
    }

    CloseHandle(overlapped.hEvent);
    if (SUCCEEDED(result) && transferred != sizeof(response)) {
        return HRESULT_FROM_WIN32(ERROR_BAD_LENGTH);
    }

    return result;
}

}  // namespace

Client::Client(const PCWSTR pipe_name) noexcept
    : pipe_name_(pipe_name) {}

ClientResult Client::transact(
    const Request& request,
    const DWORD timeout_ms) const noexcept {
    ClientResult result;

    if (pipe_name_ == nullptr || pipe_name_[0] == L'\0') {
        result.transport_result = E_INVALIDARG;
        return result;
    }

    if (!WaitNamedPipeW(pipe_name_, timeout_ms)) {
        result.transport_result = HRESULT_FROM_WIN32(GetLastError());
        return result;
    }

    constexpr DWORD client_access =
        FILE_READ_DATA |
        FILE_WRITE_DATA |
        FILE_READ_ATTRIBUTES |
        FILE_WRITE_ATTRIBUTES |
        SYNCHRONIZE;

    const HANDLE pipe = CreateFileW(
        pipe_name_,
        client_access,
        0,
        nullptr,
        OPEN_EXISTING,
        FILE_FLAG_OVERLAPPED |
            SECURITY_SQOS_PRESENT |
            SECURITY_IDENTIFICATION,
        nullptr);
    if (pipe == INVALID_HANDLE_VALUE) {
        result.transport_result = HRESULT_FROM_WIN32(GetLastError());
        return result;
    }

    DWORD read_mode = PIPE_READMODE_MESSAGE;
    result.transport_result = SetNamedPipeHandleState(pipe, &read_mode, nullptr, nullptr)
        ? write_request(pipe, request, timeout_ms)
        : HRESULT_FROM_WIN32(GetLastError());
    if (SUCCEEDED(result.transport_result)) {
        result.transport_result = read_response(pipe, result.response, timeout_ms);
    }

    CloseHandle(pipe);

    if (SUCCEEDED(result.transport_result)) {
        const Status validation = validate_response(result.response, request.request_id);
        if (validation != Status::ok) {
            result.transport_result = HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
        }
    }

    return result;
}

}  // namespace vad::ipc
