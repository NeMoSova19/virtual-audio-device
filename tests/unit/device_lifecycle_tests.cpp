#include <vad/device_lifecycle.hpp>

#include <iostream>
#include <string_view>

namespace {

int failures = 0;

void expect_state(
    const vad::DeviceLifecycle& lifecycle,
    const vad::DeviceState expected,
    const std::wstring_view scenario) {
    if (lifecycle.state() == expected) {
        return;
    }

    std::wcerr
        << L"FAIL: " << scenario
        << L"; expected=" << vad::state_name(expected)
        << L", actual=" << vad::state_name(lifecycle.state())
        << L'\n';
    ++failures;
}

void expect_transition(
    vad::DeviceLifecycle& lifecycle,
    const vad::DeviceEvent event,
    const vad::DeviceState expected,
    const std::wstring_view scenario) {
    if (!lifecycle.apply(event)) {
        std::wcerr << L"FAIL: rejected transition: " << scenario << L'\n';
        ++failures;
        return;
    }

    expect_state(lifecycle, expected, scenario);
}

void happy_path() {
    vad::DeviceLifecycle lifecycle;
    expect_state(lifecycle, vad::DeviceState::off, L"initial state");
    expect_transition(
        lifecycle,
        vad::DeviceEvent::start_requested,
        vad::DeviceState::creating,
        L"off -> creating");
    expect_transition(
        lifecycle,
        vad::DeviceEvent::creation_succeeded,
        vad::DeviceState::active,
        L"creating -> active");
    expect_transition(
        lifecycle,
        vad::DeviceEvent::stop_requested,
        vad::DeviceState::stopping,
        L"active -> stopping");
    expect_transition(
        lifecycle,
        vad::DeviceEvent::removal_completed,
        vad::DeviceState::off,
        L"stopping -> off");
}

void failure_and_retry_path() {
    vad::DeviceLifecycle lifecycle;
    expect_transition(
        lifecycle,
        vad::DeviceEvent::start_requested,
        vad::DeviceState::creating,
        L"retry setup");
    expect_transition(
        lifecycle,
        vad::DeviceEvent::creation_failed,
        vad::DeviceState::faulted,
        L"creating -> faulted");
    expect_transition(
        lifecycle,
        vad::DeviceEvent::fault_reset,
        vad::DeviceState::off,
        L"faulted -> off");
    expect_transition(
        lifecycle,
        vad::DeviceEvent::start_requested,
        vad::DeviceState::creating,
        L"retry after reset");
}

void stop_during_creation_path() {
    vad::DeviceLifecycle lifecycle;
    expect_transition(
        lifecycle,
        vad::DeviceEvent::start_requested,
        vad::DeviceState::creating,
        L"cancellation setup");
    expect_transition(
        lifecycle,
        vad::DeviceEvent::stop_requested,
        vad::DeviceState::stopping,
        L"cancel creation");
    expect_transition(
        lifecycle,
        vad::DeviceEvent::removal_completed,
        vad::DeviceState::off,
        L"cancelled creation -> off");
}

void stop_after_failure_path() {
    vad::DeviceLifecycle lifecycle;
    expect_transition(
        lifecycle,
        vad::DeviceEvent::start_requested,
        vad::DeviceState::creating,
        L"failed stop setup");
    expect_transition(
        lifecycle,
        vad::DeviceEvent::creation_failed,
        vad::DeviceState::faulted,
        L"failed stop fault");
    expect_transition(
        lifecycle,
        vad::DeviceEvent::stop_requested,
        vad::DeviceState::stopping,
        L"faulted -> stopping");
    expect_transition(
        lifecycle,
        vad::DeviceEvent::removal_completed,
        vad::DeviceState::off,
        L"fault cleanup -> off");
}

void invalid_transition_is_rejected() {
    vad::DeviceLifecycle lifecycle;
    if (lifecycle.apply(vad::DeviceEvent::creation_succeeded)) {
        std::wcerr << L"FAIL: off -> active must be rejected\n";
        ++failures;
    }
    expect_state(lifecycle, vad::DeviceState::off, L"invalid transition preserves state");
}

}  // namespace

int run_ipc_tests();

int wmain() {
    happy_path();
    failure_and_retry_path();
    stop_during_creation_path();
    stop_after_failure_path();
    invalid_transition_is_rejected();
    failures += run_ipc_tests();

    if (failures != 0) {
        std::wcerr << failures << L" lifecycle test(s) failed.\n";
        return 1;
    }

    std::wcout << L"All lifecycle and IPC tests passed.\n";
    return 0;
}
