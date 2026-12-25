# =========================================================
# WEBGPU (MORAVA_WEBGPU; docs/rendering/RHI_Plan.html, phase W)
#   MoravaDawn       a DLL around Dawn's prebuilt static library, with webgpu.h's functions exported. The prebuilt library uses
#                    the DLL C runtime in its release version; the engine uses the static one, and a debug one in Debug: a DLL
#                    with a C interface keeps them apart, and Dawn's 560 MB are linked once
#   MoravaRHIWebGPU  the RHI's backend (src/RHI/WebGPU), in C++20: Dawn's C++ header needs it
# =========================================================

# A Dawn release unpacked before, instead of the download
set(MORAVA_DAWN_DIR "" CACHE PATH "The folder of an unpacked Dawn release (empty: downloaded into the build folder)")
set(MORAVA_DAWN_VERSION v20261217.201829)
set(MORAVA_DAWN_COMMIT 2d345a2a2961091563064168fd1151fbf078aef9)
set(MORAVA_DAWN_SHA256 a060b7bc98b1a1b9ca3dd2d9b575c9189388ecfc05df5c73b82ddd3e5707f971)

set(MORAVA_DAWN_NAME Dawn-${MORAVA_DAWN_COMMIT}-windows-latest-Release)
if(MORAVA_DAWN_DIR)
    set(MORAVA_DAWN_ROOT ${MORAVA_DAWN_DIR})
else()
    set(MORAVA_DAWN_ROOT ${CMAKE_BINARY_DIR}/dawn/${MORAVA_DAWN_NAME})
    if(NOT EXISTS ${MORAVA_DAWN_ROOT}/lib/webgpu_dawn.lib)
        message(STATUS "Downloading Dawn ${MORAVA_DAWN_VERSION} (105 MB)")
        file(DOWNLOAD https://github.com/google/dawn/releases/download/${MORAVA_DAWN_VERSION}/${MORAVA_DAWN_NAME}.tar.gz
            ${CMAKE_BINARY_DIR}/dawn/dawn.tar.gz EXPECTED_HASH SHA256=${MORAVA_DAWN_SHA256} TLS_VERIFY ON)
        execute_process(COMMAND ${CMAKE_COMMAND} -E tar xzf dawn.tar.gz WORKING_DIRECTORY ${CMAKE_BINARY_DIR}/dawn COMMAND_ERROR_IS_FATAL ANY)
        file(REMOVE ${CMAKE_BINARY_DIR}/dawn/dawn.tar.gz)
    endif()
endif()
if(NOT EXISTS ${MORAVA_DAWN_ROOT}/lib/webgpu_dawn.lib)
    message(FATAL_ERROR "No Dawn in ${MORAVA_DAWN_ROOT} (lib/webgpu_dawn.lib)")
endif()
message(STATUS "WebGPU: Dawn in ${MORAVA_DAWN_ROOT}")

find_package(Threads REQUIRED)
find_package(Dawn CONFIG REQUIRED PATHS "${MORAVA_DAWN_ROOT}/lib/cmake/Dawn" NO_DEFAULT_PATH)

# The exports: every function webgpu.h declares
file(READ ${MORAVA_DAWN_ROOT}/include/dawn/webgpu.h MORAVA_WEBGPU_H)
string(REGEX MATCHALL "WGPU_EXPORT [^;(]*[ *]wgpu[A-Za-z0-9]+\\(" MORAVA_WEBGPU_FUNCTIONS "${MORAVA_WEBGPU_H}")
set(MORAVA_DAWN_DEF "LIBRARY MoravaDawn\nEXPORTS\n")
foreach(function ${MORAVA_WEBGPU_FUNCTIONS})
    string(REGEX REPLACE ".*[ *](wgpu[A-Za-z0-9]+)\\($" "\\1" function "${function}")
    string(APPEND MORAVA_DAWN_DEF "    ${function}\n")
endforeach()
file(CONFIGURE OUTPUT ${CMAKE_BINARY_DIR}/dawn/MoravaDawn.def CONTENT "${MORAVA_DAWN_DEF}" @ONLY)

add_library(MoravaDawn SHARED ${SRC_DIR}/RHI/WebGPU/Dawn/DawnLibrary.cpp ${SRC_DIR}/RHI/WebGPU/Dawn/DawnLibrary.h ${CMAKE_BINARY_DIR}/dawn/MoravaDawn.def)
set_target_properties(MoravaDawn PROPERTIES CXX_STANDARD 20 MSVC_RUNTIME_LIBRARY MultiThreadedDLL DEBUG_POSTFIX "")
target_link_libraries(MoravaDawn PRIVATE dawn::webgpu_dawn)
# Tint's own headers (SPIR-V to WGSL): Dawn's sources include each other from this folder
target_compile_options(MoravaDawn PRIVATE /Zc:preprocessor) # (Tint's headers use __VA_OPT__)
# One header they need isn't in the release, Dawn's src/utils/compiler.h: the three of its macros they use
file(CONFIGURE OUTPUT ${CMAKE_BINARY_DIR}/dawn/missing/src/utils/compiler.h CONTENT
"#pragma once
#define DAWN_LIKELY(x) (x)
#define DAWN_UNLIKELY(x) (x)
#define DAWN_UNSAFE_BUFFERS(...) __VA_ARGS__
" @ONLY)
target_include_directories(MoravaDawn SYSTEM PRIVATE ${MORAVA_DAWN_ROOT}/include/src/tint ${MORAVA_DAWN_ROOT}/include ${CMAKE_BINARY_DIR}/dawn/missing)
# Dawn on Direct3D 12 compiles its shaders with Microsoft's DXC, looked for beside it: the Vulkan SDK has one
if(EXISTS "$ENV{VULKAN_SDK}/Bin/dxcompiler.dll")
    add_custom_command(TARGET MoravaDawn POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different "$ENV{VULKAN_SDK}/Bin/dxcompiler.dll" $<TARGET_FILE_DIR:MoravaDawn>)
endif()

# The licenses of what a game on WebGPU ships more (GameBuilder adds them to its notices): Dawn with the libraries linked into it,
# and DXC. Dawn's release has no license files; these are from the projects' repositories
set(MORAVA_WEBGPU_NOTICES ${CMAKE_BINARY_DIR}/dawn/THIRD_PARTY_NOTICES_WEBGPU.txt)
set(text "\n\n\nWebGPU (MoravaDawn.dll, dxcompiler.dll)\n========================================\n")
foreach(entry "Dawn|Dawn" "WebGPU headers|webgpu-headers" "Abseil|Abseil" "SPIRV-Tools|SPIRV-Tools" "DirectX headers|DirectX-Headers"
        "DirectX Shader Compiler|DXC" "DirectX Shader Compiler, third-party notices|DXC_ThirdParty")
    string(REPLACE "|" ";" parts "${entry}")
    list(GET parts 0 name)
    list(GET parts 1 file)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/vendor/dawn/licenses/${file}.txt)
    file(READ ${CMAKE_CURRENT_SOURCE_DIR}/vendor/dawn/licenses/${file}.txt license)
    string(APPEND text "\n\n--------------------------------------------------------------------------------\n${name}\n--------------------------------------------------------------------------------\n\n${license}")
endforeach()
file(WRITE ${MORAVA_WEBGPU_NOTICES} "${text}")
add_custom_command(TARGET MoravaDawn POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different ${MORAVA_WEBGPU_NOTICES} $<TARGET_FILE_DIR:MoravaDawn>)

file(GLOB MORAVA_WEBGPU_SOURCES CONFIGURE_DEPENDS ${SRC_DIR}/RHI/WebGPU/*.cpp ${SRC_DIR}/RHI/WebGPU/*.h)
add_library(MoravaRHIWebGPU STATIC ${MORAVA_WEBGPU_SOURCES})
set_target_properties(MoravaRHIWebGPU PROPERTIES CXX_STANDARD 20)
target_include_directories(MoravaRHIWebGPU PRIVATE ${SRC_DIR})
target_include_directories(MoravaRHIWebGPU SYSTEM PRIVATE ${MORAVA_DAWN_ROOT}/include)
target_link_libraries(MoravaRHIWebGPU PRIVATE spdlog glfw) # (glfw: the window's native handle, for its surface)
target_link_libraries(MoravaRHIWebGPU PUBLIC MoravaDawn)
target_compile_options(MoravaRHIWebGPU PRIVATE /utf-8 $<$<BOOL:${MORAVA_WARNINGS_AS_ERRORS}>:/WX>)
target_compile_definitions(MoravaRHIWebGPU PRIVATE NOMINMAX)
target_link_libraries(MoravaCore PUBLIC MoravaRHIWebGPU)

# Loaded when a WebGPU device is first made: an editor or a game on Vulkan runs without MoravaDawn.dll
foreach(tgt ${PROJECT_NAME} MoravaPlayer)
    if(TARGET ${tgt})
        target_link_libraries(${tgt} PRIVATE delayimp)
        target_link_options(${tgt} PRIVATE /DELAYLOAD:MoravaDawn.dll)
    endif()
endforeach()
