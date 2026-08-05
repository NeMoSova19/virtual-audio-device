add_library(vad_compiler_options INTERFACE)

target_compile_features(vad_compiler_options INTERFACE cxx_std_23)

if(MSVC)
    target_compile_options(
        vad_compiler_options
        INTERFACE
            /std:c++latest
            /permissive-
            /Zc:__cplusplus
            /W4
    )

    target_compile_definitions(
        vad_compiler_options
        INTERFACE
            NOMINMAX
            WIN32_LEAN_AND_MEAN
            UNICODE
            _UNICODE
    )
else()
    message(FATAL_ERROR "The user-mode project currently requires MSVC.")
endif()
