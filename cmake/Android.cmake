# Android (docs/android/Android_Export_Plan.html, phase 2): the core and the player alone, the player as libMoravaPlayer.so for an
# app. Configured with the NDK's toolchain file; Tools/Android/Build-App.ps1 does that and makes the app:
#
#     cmake -G Ninja -DCMAKE_TOOLCHAIN_FILE=<ndk>/build/cmake/android.toolchain.cmake -DANDROID_ABI=arm64-v8a
#           -DANDROID_PLATFORM=android-29 -DANDROID_STL=c++_shared -DCMAKE_BUILD_TYPE=Debug <source folder>
#
# Included at the top of CMakeLists.txt when the system is Android, before the options are read.

# Vulkan is the one graphics API. No editor, so no shader compiler, no model import, no file dialogs and no ImGui; no GLFW; C#
# comes as a finished library with the game (src/Scripting/ScriptHostAot.cpp), not through .NET
set(MORAVA_SCENE "" CACHE STRING "" FORCE)
set(MORAVA_VULKAN ON CACHE BOOL "" FORCE)
foreach(option MORAVA_OPENGL MORAVA_DIRECTX11 MORAVA_WEBGPU MORAVA_D3D12 MORAVA_MONO MORAVA_SCRIPTING)
    set(${option} OFF CACHE BOOL "" FORCE)
endforeach()

# Phones with 16 KB pages (Google Play asks for it since Android 15)
add_link_options(-Wl,-z,max-page-size=16384)
# Without what nothing uses (the older classes come with much of that)
add_link_options(-Wl,--gc-sections)
# What is missing is said by the linker, not by the phone when it loads the library
add_link_options(-Wl,--no-undefined)

# The engine's sources an Android build leaves out, beside those of the APIs it doesn't have (regular expressions, below src/):
# the desktop's window, input, files and dialogs
set(MORAVA_SOURCES_NOT_ON_ANDROID
    "^Platform/(GLFW|Desktop)/"
    "^Core/FileDialogs\\."
    "^EnvMap/EditorLayerLegacy\\."
)

# The system's side: NativeActivity's loop from the NDK, which the core's window takes its events from, and the system's libraries.
# The system calls two functions nothing in the program does, so the linker has to be told to keep them
function(morava_link_android core player)
    set(glue_dir ${ANDROID_NDK}/sources/android/native_app_glue)
    add_library(native_app_glue STATIC ${glue_dir}/android_native_app_glue.c)
    target_include_directories(native_app_glue PUBLIC ${glue_dir})
    target_link_libraries(${core} PUBLIC native_app_glue android log)
    target_link_options(${player} PRIVATE "-Wl,-u,ANativeActivity_onCreate" "-Wl,-u,Java_com_moravaengine_player_MoravaActivity_setSurfaceSize")
    set_target_properties(${player} PROPERTIES DEBUG_POSTFIX "") # (a library's setting gives Debug libraries a d at the end: the app loads it by its name)
endfunction()
