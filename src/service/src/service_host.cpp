#include "service_host.hpp"

#include <vad/product.hpp>

namespace vad::service {

ServiceHost::ServiceHost() noexcept
    : command_handler_(software_device_),
      pipe_server_(product::control_pipe_name.data()) {}

int ServiceHost::dispatch() noexcept {
    SERVICE_TABLE_ENTRYW service_table[] = {
        {
            const_cast<PWSTR>(product::service_name.data()),
            &ServiceHost::service_main,
        },
        {nullptr, nullptr},
    };

    if (!StartServiceCtrlDispatcherW(service_table)) {
        return static_cast<int>(GetLastError());
    }

    return 0;
}

ServiceHost& ServiceHost::instance() noexcept {
    static ServiceHost host;
    return host;
}

void WINAPI ServiceHost::service_main(
    const DWORD argument_count,
    PWSTR* const arguments) noexcept {
    UNREFERENCED_PARAMETER(argument_count);
    UNREFERENCED_PARAMETER(arguments);
    instance().run();
}

DWORD WINAPI ServiceHost::control_handler(
    const DWORD control,
    const DWORD event_type,
    void* const event_data,
    void* const context) noexcept {
    UNREFERENCED_PARAMETER(event_type);
    UNREFERENCED_PARAMETER(event_data);

    if (context == nullptr) {
        return ERROR_INVALID_PARAMETER;
    }

    return static_cast<ServiceHost*>(context)->handle_control(control);
}

void ServiceHost::run() noexcept {
    status_handle_ = RegisterServiceCtrlHandlerExW(
        product::service_name.data(),
        &ServiceHost::control_handler,
        this);
    if (status_handle_ == nullptr) {
        return;
    }

    status_.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
    if (!report_status(SERVICE_START_PENDING, NO_ERROR, 20'000)) {
        return;
    }

    stop_event_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (stop_event_ == nullptr) {
        const DWORD error = GetLastError();
        static_cast<void>(report_status(SERVICE_STOPPED, error, 0));
        return;
    }

    command_handler_.set_cancellation_event(stop_event_);
    const HRESULT pipe_result = pipe_server_.start(command_handler_);
    if (FAILED(pipe_result)) {
        command_handler_.set_cancellation_event(nullptr);
        CloseHandle(stop_event_);
        stop_event_ = nullptr;
        static_cast<void>(report_status(
            SERVICE_STOPPED,
            win32_error_from_hresult(pipe_result),
            0));
        return;
    }

    if (!report_status(SERVICE_RUNNING, NO_ERROR, 0)) {
        pipe_server_.stop();
        command_handler_.set_cancellation_event(nullptr);
        CloseHandle(stop_event_);
        stop_event_ = nullptr;
        return;
    }

    const DWORD wait_result = WaitForSingleObject(stop_event_, INFINITE);
    const DWORD wait_error = wait_result == WAIT_OBJECT_0 ? NO_ERROR : GetLastError();

    {
        const std::scoped_lock lock{status_mutex_};
        if (status_.dwCurrentState != SERVICE_STOP_PENDING) {
            status_.dwCurrentState = SERVICE_STOP_PENDING;
        }
    }
    static_cast<void>(report_status(SERVICE_STOP_PENDING, NO_ERROR, 10'000));

    pipe_server_.stop();
    static_cast<void>(software_device_.stop());
    command_handler_.set_cancellation_event(nullptr);
    CloseHandle(stop_event_);
    stop_event_ = nullptr;

    static_cast<void>(report_status(SERVICE_STOPPED, wait_error, 0));
}

DWORD ServiceHost::handle_control(const DWORD control) noexcept {
    if (control != SERVICE_CONTROL_STOP && control != SERVICE_CONTROL_SHUTDOWN) {
        return ERROR_CALL_NOT_IMPLEMENTED;
    }

    {
        const std::scoped_lock lock{status_mutex_};
        if (status_.dwCurrentState != SERVICE_RUNNING) {
            return NO_ERROR;
        }
    }

    static_cast<void>(report_status(SERVICE_STOP_PENDING, NO_ERROR, 10'000));
    if (stop_event_ != nullptr) {
        SetEvent(stop_event_);
    }

    return NO_ERROR;
}

bool ServiceHost::report_status(
    const DWORD state,
    const DWORD exit_code,
    const DWORD wait_hint) noexcept {
    const std::scoped_lock lock{status_mutex_};

    status_.dwCurrentState = state;
    status_.dwWin32ExitCode = exit_code;
    status_.dwServiceSpecificExitCode = 0;
    status_.dwWaitHint = wait_hint;
    status_.dwControlsAccepted = state == SERVICE_RUNNING
        ? SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN
        : 0;

    if (state == SERVICE_START_PENDING || state == SERVICE_STOP_PENDING) {
        status_.dwCheckPoint = checkpoint_++;
    } else {
        status_.dwCheckPoint = 0;
    }

    return SetServiceStatus(status_handle_, &status_) != FALSE;
}

DWORD ServiceHost::win32_error_from_hresult(const HRESULT result) noexcept {
    if (HRESULT_FACILITY(result) == FACILITY_WIN32) {
        return HRESULT_CODE(result);
    }

    return ERROR_GEN_FAILURE;
}

}  // namespace vad::service
