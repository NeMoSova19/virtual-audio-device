#pragma once

#include <Windows.h>

#include <vad/ipc_protocol.hpp>

namespace vad::ipc {

struct ClientResult final {
    HRESULT transport_result{E_FAIL};
    Response response{};
};

class Client final {
public:
    explicit Client(PCWSTR pipe_name) noexcept;

    [[nodiscard]] ClientResult transact(
        const Request& request,
        DWORD timeout_ms = 5'000) const noexcept;

private:
    PCWSTR pipe_name_;
};

}  // namespace vad::ipc
