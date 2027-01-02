# The license notices a shipped game carries (docs/engine/Game_Engine_Runtime_Guide.html, 11.5): one entry for each library
# in the player. The editor's own libraries (ImGui, assimp, shaderc) don't count. Run after the player links, so its template
# has the file:
#   cmake -DSOURCE_DIR=<repository> -DDOTNET_DIR=<.NET install> -DOUTPUT=<file> [-DEXTRA_NOTICES=<name|file^^...>] [-DWITH_D3D12=ON] -P cmake/ThirdPartyNotices.cmake
# or for a phone's player (Tools/Android/Build-App.ps1 -Template), which has Java libraries and the C++ library with it, and no .NET
# (a game's scripts bring their part of it with them: docs/android/Android_Export_Plan.html, phase 6):
#   cmake -DSOURCE_DIR=<repository> -DANDROID_LIBRARIES=<Tools/Android/Get-Libraries.ps1's folder> -DANDROID_NDK=<NDK> -DOUTPUT=<file> -P cmake/ThirdPartyNotices.cmake
#
# EXTRA_NOTICES: libraries found on the build machine, each with its license file's absolute path (macOS: the Vulkan loader
# and MoltenVK the app carries). Not on Windows: cmd, which runs the command in a Ninja build, takes the | for a pipe
#
# An entry: name; the file with its license, relative to the repository; optionally, for a library that has it in a comment of
# its header, the text the license begins with and the text after it (default: the comment's end). A missing file fails the
# build: a game must not ship without its notice.

set(MORAVA_NOTICES
    "MoravaEngine|LICENSE"
    "Jolt Physics|vendor/cross-platform/JoltPhysics/LICENSE"
    "miniaudio|vendor/cross-platform/miniaudio/LICENSE"
    "GLFW|vendor/cross-platform/glfw/LICENSE.md"
    "GLEW|vendor/GLEW/LICENSE.txt"
    "GLM|vendor/cross-platform/glm/copying.txt"
    "EnTT|vendor/entt/LICENSE"
    "yaml-cpp|vendor/cross-platform/yaml-cpp/LICENSE"
    "spdlog|vendor/spdlog/LICENSE"
    "{fmt}|vendor/spdlog/include/spdlog/fmt/bundled/LICENSE.rst"
    "Vulkan Memory Allocator|vendor/VulkanMemoryAllocator/vk_mem_alloc.h|Copyright (c)|#ifndef AMD_VULKAN_MEMORY_ALLOCATOR_H"
    "SPIRV-Cross|vendor/cross-platform/SPIRV-Cross/LICENSE"
    "Native File Dialog Extended|vendor/cross-platform/nativefiledialog-extended/LICENSE"
    "Box2D|vendor/box2d/LICENSE"
    "msdf-atlas-gen|vendor/msdf-atlas-gen/LICENSE.txt"
    "msdfgen|vendor/msdf-atlas-gen/msdfgen/LICENSE.txt"
    "FreeType|vendor/msdf-atlas-gen/msdfgen/freetype/docs/FTL.TXT"
    "LodePNG|vendor/msdf-atlas-gen/msdfgen/lib/lodepng.cpp|Copyright (c)"
    "stb_image|src/stb_image.h|This software is available under 2 licenses"
    "bc7enc|vendor/bc7enc/LICENSE"
    "ASTC Encoder|vendor/astcenc/LICENSE.txt"
    "LZ4|vendor/lz4/LICENSE"
    "SMAA|vendor/smaa/LICENSE.txt"
    "FidelityFX Super Resolution 1.0|vendor/ffx-fsr1/LICENSE.txt"
)

if(WITH_D3D12)
    list(APPEND MORAVA_NOTICES "D3D12 Memory Allocator|vendor/D3D12MemoryAllocator/LICENSE.txt")
endif()

if(ANDROID_LIBRARIES)
    list(FILTER MORAVA_NOTICES EXCLUDE REGEX "^(GLFW|GLEW|Native File Dialog Extended)\\|") # (the desktop's)
    file(GLOB apache "${ANDROID_LIBRARIES}/appcompat-[0-9]*/META-INF/androidx/appcompat/appcompat/LICENSE.txt")
    list(LENGTH apache count)
    if(NOT count EQUAL 1)
        message(FATAL_ERROR "License notices: AppCompat's license isn't in ${ANDROID_LIBRARIES}")
    endif()
    list(APPEND MORAVA_NOTICES
        "Android Jetpack with GameActivity, Kotlin, Guava's ListenableFuture, JSpecify|${apache}"
        "LLVM's C++ library|${ANDROID_NDK}/NOTICE.toolchain|The LLVM Project is under|Software from third parties included"
        "LLVM's C++ library, older parts|${ANDROID_NDK}/NOTICE.toolchain|The libc++ library is dual licensed|The LLVM Project is under")
endif()

if(EXTRA_NOTICES)
    string(REPLACE "^^" ";" extra "${EXTRA_NOTICES}")
    list(APPEND MORAVA_NOTICES ${extra})
endif()

set(text "Third-party software in this game\n=================================\n\nParts of the MoravaEngine's renderer are based on Hazel (https://github.com/TheCherno/Hazel), under the Apache License 2.0, whose text is the first below.\n")

foreach(entry ${MORAVA_NOTICES})
    string(REPLACE "|" ";" parts "${entry}")
    list(LENGTH parts count)
    list(GET parts 0 name)
    list(GET parts 1 file)
    if(IS_ABSOLUTE "${file}")
        set(path "${file}")
    else()
        set(path "${SOURCE_DIR}/${file}")
    endif()
    if(NOT EXISTS "${path}")
        message(FATAL_ERROR "License notices: ${name}: ${file} doesn't exist (submodules checked out?)")
    endif()
    file(READ "${path}" license)
    if(count GREATER 2)
        list(GET parts 2 marker)
        string(FIND "${license}" "${marker}" begin)
        if(begin EQUAL -1)
            message(FATAL_ERROR "License notices: ${name}: '${marker}' isn't in ${file}")
        endif()
        string(SUBSTRING "${license}" ${begin} -1 license)
        set(after "*/")
        if(count GREATER 3)
            list(GET parts 3 after)
        endif()
        string(FIND "${license}" "${after}" end)
        if(NOT end EQUAL -1)
            string(SUBSTRING "${license}" 0 ${end} license)
        endif()
    endif()
    string(APPEND text "\n\n--------------------------------------------------------------------------------\n${name}\n--------------------------------------------------------------------------------\n\n${license}")
endforeach()

# .NET: the runtime the game carries, with its own list of what is in it
set(dotnet LICENSE.txt ThirdPartyNotices.txt)
if(ANDROID_LIBRARIES)
    set(dotnet)
endif()
foreach(file ${dotnet})
    set(path "${DOTNET_DIR}/${file}")
    if(NOT EXISTS "${path}")
        message(FATAL_ERROR "License notices: .NET: ${path} doesn't exist")
    endif()
    file(READ "${path}" license)
    string(APPEND text "\n\n--------------------------------------------------------------------------------\n.NET (${file})\n--------------------------------------------------------------------------------\n\n${license}")
endforeach()

file(WRITE "${OUTPUT}" "${text}")
