#pragma once

#include <Windows.h>

#include <atomic>
#include <mutex>
#include <thread>

#include <vad/ipc_protocol.hpp>

namespace vad::service {

class RequestHandler {
public:
    virtual ~RequestHandler() = default;
    [[nodiscard]] virtual ipc::Response handle(const ipc::Request& request) noexcept = 0;
};

class NamedPipeServer final {
public:
    explicit NamedPipeServer(PCWSTR pipe_name) noexcept;
    ~NamedPipeServer();

    NamedPipeServer(const NamedPipeServer&) = delete;
    NamedPipeServer& operator=(const NamedPipeServer&) = delete;

    [[nodiscard]] HRESULT start(RequestHandler& handler) noexcept;
    void stop() noexcept;
    [[nodiscard]] bool running() const noexcept;

private:
    void run() noexcept;
    [[nodiscard]] HANDLE create_pipe() const noexcept;
    [[nodiscard]] bool serve_client(HANDLE pipe) noexcept;
    [[nodiscard]] bool authorize_client(HANDLE pipe) const noexcept;
    [[nodiscard]] HRESULT connect_client(HANDLE pipe, OVERLAPPED& overlapped) const noexcept;
    [[nodiscard]] HRESULT read_request(
        HANDLE pipe,
        ipc::Request& request,
        OVERLAPPED& overlapped) const noexcept;
    [[nodiscard]] HRESULT write_response(
        HANDLE pipe,
        const ipc::Response& response,
        OVERLAPPED& overlapped) const noexcept;
    [[nodiscard]] HRESULT wait_for_io(
        HANDLE pipe,
        OVERLAPPED& overlapped,
        DWORD& transferred,
        DWORD timeout_ms) const noexcept;

    PCWSTR pipe_name_;
    HANDLE stop_event_{nullptr};
    HANDLE ready_event_{nullptr};
    std::thread worker_;
    std::mutex lifecycle_mutex_;
    RequestHandler* handler_{nullptr};
    std::atomic<HRESULT> startup_result_{E_PENDING};
    std::atomic<bool> running_{false};
};

}  // namespace vad::service
