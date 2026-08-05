#pragma once

#include <Windows.h>

#include <mutex>

#include "device_command_handler.hpp"
#include "named_pipe_server.hpp"
#include "software_device.hpp"

namespace vad::service {

class ServiceHost final {
public:
    [[nodiscard]] static int dispatch() noexcept;

private:
    ServiceHost() noexcept;

    static ServiceHost& instance() noexcept;
    static void WINAPI service_main(DWORD argument_count, PWSTR* arguments) noexcept;
    static DWORD WINAPI control_handler(
        DWORD control,
        DWORD event_type,
        void* event_data,
        void* context) noexcept;

    void run() noexcept;
    DWORD handle_control(DWORD control) noexcept;
    bool report_status(DWORD state, DWORD exit_code, DWORD wait_hint) noexcept;
    static DWORD win32_error_from_hresult(HRESULT result) noexcept;

    std::mutex status_mutex_;
    SERVICE_STATUS_HANDLE status_handle_{nullptr};
    SERVICE_STATUS status_{};
    DWORD checkpoint_{1};
    HANDLE stop_event_{nullptr};
    SoftwareDevice software_device_;
    DeviceCommandHandler command_handler_;
    NamedPipeServer pipe_server_;
};

}  // namespace vad::service
