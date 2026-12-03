#include "named_pipe_server.hpp"

#include <sddl.h>

namespace vad::service {
namespace {

constexpr DWORD client_io_timeout_ms = 2'000;

constexpr PCWSTR pipe_security_sddl =
    L"D:P"
    L"(D;;GA;;;NU)"
    L"(D;;GA;;;AN)"
    L"(A;;GA;;;SY)"
    L"(A;;GA;;;BA)"
    // Read/write data and attributes plus SYNCHRONIZE, but not
    // FILE_CREATE_PIPE_INSTANCE, for the active interactive user.
    L"(A;;0x00100183;;;IU)";

bool token_is_member(const HANDLE token, const WELL_KNOWN_SID_TYPE sid_type) noexcept {
    BYTE sid_buffer[SECURITY_MAX_SID_SIZE]{};
    DWORD sid_size = sizeof(sid_buffer);
    if (!CreateWellKnownSid(sid_type, nullptr, sid_buffer, &sid_size)) {
        return false;
    }

    BOOL is_member = FALSE;
    return CheckTokenMembership(token, sid_buffer, &is_member) != FALSE && is_member != FALSE;
}

}  // namespace

NamedPipeServer::NamedPipeServer(const PCWSTR pipe_name) noexcept
    : pipe_name_(pipe_name),
      stop_event_(CreateEventW(nullptr, TRUE, FALSE, nullptr)),
      ready_event_(CreateEventW(nullptr, TRUE, FALSE, nullptr)) {}

NamedPipeServer::~NamedPipeServer() {
    stop();

    if (ready_event_ != nullptr) {
        CloseHandle(ready_event_);
        ready_event_ = nullptr;
    }
    if (stop_event_ != nullptr) {
        CloseHandle(stop_event_);
        stop_event_ = nullptr;
    }
}

HRESULT NamedPipeServer::start(RequestHandler& handler) noexcept {
    const std::scoped_lock lock{lifecycle_mutex_};

    if (worker_.joinable()) {
        return S_FALSE;
    }
    if (stop_event_ == nullptr || ready_event_ == nullptr) {
        return HRESULT_FROM_WIN32(ERROR_NOT_ENOUGH_MEMORY);
    }

    ResetEvent(stop_event_);
    ResetEvent(ready_event_);
    handler_ = &handler;
    startup_result_.store(E_PENDING);
    running_.store(false);

    try {
        worker_ = std::thread{&NamedPipeServer::run, this};
    } catch (...) {
        handler_ = nullptr;
        return E_OUTOFMEMORY;
    }

    const DWORD wait_result = WaitForSingleObject(ready_event_, 5'000);
    if (wait_result != WAIT_OBJECT_0) {
        const DWORD wait_error = wait_result == WAIT_FAILED
            ? GetLastError()
            : ERROR_GEN_FAILURE;
        SetEvent(stop_event_);
        worker_.join();
        handler_ = nullptr;
        return wait_result == WAIT_TIMEOUT
            ? HRESULT_FROM_WIN32(ERROR_TIMEOUT)
            : HRESULT_FROM_WIN32(wait_error);
    }

    const HRESULT result = startup_result_.load();
    if (FAILED(result)) {
        worker_.join();
        handler_ = nullptr;
    }
    return result;
}

void NamedPipeServer::stop() noexcept {
    const std::scoped_lock lock{lifecycle_mutex_};

    if (!worker_.joinable()) {
        return;
    }

    SetEvent(stop_event_);
    worker_.join();
    handler_ = nullptr;
    running_.store(false);
}

bool NamedPipeServer::running() const noexcept {
    return running_.load();
}

void NamedPipeServer::run() noexcept {
    HANDLE pipe = create_pipe();
    if (pipe == nullptr || pipe == INVALID_HANDLE_VALUE) {
        startup_result_.store(HRESULT_FROM_WIN32(GetLastError()));
        SetEvent(ready_event_);
        return;
    }

    OVERLAPPED overlapped{};
    overlapped.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (overlapped.hEvent == nullptr) {
        const HRESULT event_result = HRESULT_FROM_WIN32(GetLastError());
        CloseHandle(pipe);
        startup_result_.store(event_result);
        SetEvent(ready_event_);
        return;
    }

    startup_result_.store(S_OK);
    running_.store(true);
    SetEvent(ready_event_);

    while (WaitForSingleObject(stop_event_, 0) != WAIT_OBJECT_0) {
        const HRESULT connect_result = connect_client(pipe, overlapped);
        if (FAILED(connect_result)) {
            break;
        }

        static_cast<void>(serve_client(pipe));
        DisconnectNamedPipe(pipe);
    }

    CloseHandle(overlapped.hEvent);
    CancelIoEx(pipe, nullptr);
    DisconnectNamedPipe(pipe);
    CloseHandle(pipe);
    running_.store(false);
}

HANDLE NamedPipeServer::create_pipe() const noexcept {
    PSECURITY_DESCRIPTOR security_descriptor = nullptr;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(
            pipe_security_sddl,
            SDDL_REVISION_1,
            &security_descriptor,
            nullptr)) {
        return INVALID_HANDLE_VALUE;
    }

    SECURITY_ATTRIBUTES security_attributes{};
    security_attributes.nLength = sizeof(security_attributes);
    security_attributes.lpSecurityDescriptor = security_descriptor;
    security_attributes.bInheritHandle = FALSE;

    const HANDLE pipe = CreateNamedPipeW(
        pipe_name_,
        PIPE_ACCESS_DUPLEX |
            FILE_FLAG_OVERLAPPED |
            FILE_FLAG_FIRST_PIPE_INSTANCE,
        PIPE_TYPE_MESSAGE |
            PIPE_READMODE_MESSAGE |
            PIPE_WAIT |
            PIPE_REJECT_REMOTE_CLIENTS,
        1,
        4'096,
        4'096,
        5'000,
        &security_attributes);

    const DWORD pipe_error = pipe == INVALID_HANDLE_VALUE ? GetLastError() : ERROR_SUCCESS;
    LocalFree(security_descriptor);
    SetLastError(pipe_error);
    return pipe;
}

bool NamedPipeServer::serve_client(const HANDLE pipe) noexcept {
    OVERLAPPED overlapped{};
    overlapped.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (overlapped.hEvent == nullptr) {
        return false;
    }

    ipc::Request request;
    const HRESULT read_result = read_request(pipe, request, overlapped);
    if (FAILED(read_result)) {
        CloseHandle(overlapped.hEvent);
        return false;
    }

    ipc::Response response;
    const ipc::Status validation = ipc::validate_request(request);
    if (validation != ipc::Status::ok) {
        response = ipc::make_response(request, validation, DeviceState::off);
    } else if (!authorize_client(pipe)) {
        response = ipc::make_response(
            request,
            ipc::Status::access_denied,
            DeviceState::off,
            static_cast<std::int32_t>(HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED)));
    } else if (handler_ == nullptr) {
        response = ipc::make_response(
            request,
            ipc::Status::service_stopping,
            DeviceState::off,
            static_cast<std::int32_t>(HRESULT_FROM_WIN32(ERROR_SHUTDOWN_IN_PROGRESS)));
    } else {
        response = handler_->handle(request);
    }

    const HRESULT write_result = write_response(pipe, response, overlapped);
    CloseHandle(overlapped.hEvent);
    return SUCCEEDED(write_result);
}

bool NamedPipeServer::authorize_client(const HANDLE pipe) const noexcept {
    ULONG client_process_id = 0;
    if (!GetNamedPipeClientProcessId(pipe, &client_process_id) || client_process_id == 0) {
        return false;
    }

    DWORD client_session_id = 0;
    if (!ProcessIdToSessionId(client_process_id, &client_session_id)) {
        return false;
    }

    if (!ImpersonateNamedPipeClient(pipe)) {
        return false;
    }

    HANDLE token = nullptr;
    const bool token_opened = OpenThreadToken(
        GetCurrentThread(),
        TOKEN_QUERY,
        TRUE,
        &token) != FALSE;

    bool authorized = false;
    if (token_opened) {
        const bool is_system = token_is_member(token, WinLocalSystemSid);
        const bool is_administrator = token_is_member(token, WinBuiltinAdministratorsSid);
        const bool is_active_interactive_user =
            token_is_member(token, WinInteractiveSid) &&
            client_session_id == WTSGetActiveConsoleSessionId();
        authorized = is_system || is_administrator || is_active_interactive_user;
        CloseHandle(token);
    }

    if (!RevertToSelf()) {
        // Continuing would leave the service worker under the client's token.
        ExitProcess(ERROR_CANNOT_IMPERSONATE);
    }

    return authorized;
}

HRESULT NamedPipeServer::connect_client(
    const HANDLE pipe,
    OVERLAPPED& overlapped) const noexcept {
    ResetEvent(overlapped.hEvent);
    if (ConnectNamedPipe(pipe, &overlapped)) {
        return S_OK;
    }

    const DWORD error = GetLastError();
    if (error == ERROR_PIPE_CONNECTED) {
        return S_OK;
    }
    if (error != ERROR_IO_PENDING) {
        return HRESULT_FROM_WIN32(error);
    }

    DWORD transferred = 0;
    return wait_for_io(pipe, overlapped, transferred, INFINITE);
}

HRESULT NamedPipeServer::read_request(
    const HANDLE pipe,
    ipc::Request& request,
    OVERLAPPED& overlapped) const noexcept {
    ResetEvent(overlapped.hEvent);
    DWORD transferred = 0;
    if (!ReadFile(pipe, &request, sizeof(request), &transferred, &overlapped)) {
        const DWORD error = GetLastError();
        if (error != ERROR_IO_PENDING) {
            return HRESULT_FROM_WIN32(error);
        }

        const HRESULT wait_result = wait_for_io(
            pipe, overlapped, transferred, client_io_timeout_ms);
        if (FAILED(wait_result)) {
            return wait_result;
        }
    }

    return transferred == sizeof(request)
        ? S_OK
        : HRESULT_FROM_WIN32(ERROR_BAD_LENGTH);
}

HRESULT NamedPipeServer::write_response(
    const HANDLE pipe,
    const ipc::Response& response,
    OVERLAPPED& overlapped) const noexcept {
    ResetEvent(overlapped.hEvent);
    DWORD transferred = 0;
    if (!WriteFile(pipe, &response, sizeof(response), &transferred, &overlapped)) {
        const DWORD error = GetLastError();
        if (error != ERROR_IO_PENDING) {
            return HRESULT_FROM_WIN32(error);
        }

        const HRESULT wait_result = wait_for_io(
            pipe, overlapped, transferred, client_io_timeout_ms);
        if (FAILED(wait_result)) {
            return wait_result;
        }
    }

    return transferred == sizeof(response)
        ? S_OK
        : HRESULT_FROM_WIN32(ERROR_WRITE_FAULT);
}

HRESULT NamedPipeServer::wait_for_io(
    const HANDLE pipe,
    OVERLAPPED& overlapped,
    DWORD& transferred,
    const DWORD timeout_ms) const noexcept {
    const HANDLE wait_handles[] = {stop_event_, overlapped.hEvent};
    const DWORD wait_result = WaitForMultipleObjects(2, wait_handles, FALSE, timeout_ms);
    if (wait_result != WAIT_OBJECT_0 + 1) {
        const DWORD wait_error = wait_result == WAIT_FAILED
            ? GetLastError()
            : wait_result == WAIT_TIMEOUT ? ERROR_TIMEOUT : ERROR_OPERATION_ABORTED;
        CancelIoEx(pipe, &overlapped);
        static_cast<void>(GetOverlappedResult(pipe, &overlapped, &transferred, TRUE));
        return HRESULT_FROM_WIN32(wait_error);
    }

    if (!GetOverlappedResult(pipe, &overlapped, &transferred, FALSE)) {
        return HRESULT_FROM_WIN32(GetLastError());
    }
    return S_OK;
}

}  // namespace vad::service
