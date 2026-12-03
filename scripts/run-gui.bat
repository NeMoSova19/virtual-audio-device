@echo off
setlocal

set "VAD_ROOT=%~dp0.."
set "VAD_APP=%VAD_ROOT%\out\Release\x64\VirtualAudioApp.exe"
set "QT_ROOT=%VADQtRoot%"
if not defined QT_ROOT set "QT_ROOT=%LOCALAPPDATA%\Qt\6.10.3\msvc2022_64"

if not exist "%VAD_APP%" (
    echo VirtualAudioApp.exe was not found:
    echo %VAD_APP%
    pause
    exit /b 1
)

if not exist "%QT_ROOT%\bin\Qt6Core.dll" (
    echo Qt 6.10.3 runtime was not found:
    echo %QT_ROOT%
    pause
    exit /b 2
)

set "PATH=%QT_ROOT%\bin;%PATH%"
set "QT_PLUGIN_PATH=%QT_ROOT%\plugins"

pushd "%VAD_ROOT%" || exit /b 3
start "" "%VAD_APP%"
set "VAD_LAUNCH_RESULT=%ERRORLEVEL%"
popd

exit /b %VAD_LAUNCH_RESULT%
