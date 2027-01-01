# Android (docs/android/Android_Export_Plan.html, phase 2): the core and the player alone, the player as libMoravaPlayer.so for an
# app. Configured with the NDK's toolchain file; Tools/Android/Build-App.ps1 does that and makes the app:
#
#     cmake -G Ninja -DCMAKE_TOOLCHAIN_FILE=<ndk>/build/cmake/android.toolchain.cmake -DANDROID_ABI=arm64-v8a
#           -DANDROID_PLATFORM=android-29 -DANDROID_STL=c++_shared -DCMAKE_BUILD_TYPE=Debug
#           -DMORAVA_GAME_ACTIVITY=<games-activity's folder of Tools/Android/Get-Libraries.ps1> <source folder>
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

# The system's side: the native half of Google's GameActivity, a finished library with the loop the core's window takes its events
# from, and the system's libraries. Java calls three functions nothing in the program does, so the linker has to be told to keep them
set(MORAVA_GAME_ACTIVITY "" CACHE PATH "The unpacked games-activity library (Tools/Android/Get-Libraries.ps1)")
function(morava_link_android core player)
    set(module ${MORAVA_GAME_ACTIVITY}/prefab/modules/game-activity_static)
    set(library ${module}/libs/android.${ANDROID_ABI}/libgame-activity_static.a)
    if(NOT EXISTS ${library})
        message(FATAL_ERROR "GameActivity isn't in MORAVA_GAME_ACTIVITY ('${MORAVA_GAME_ACTIVITY}'): Tools/Android/Build-App.ps1 downloads it and sets this")
    endif()
    add_library(game_activity STATIC IMPORTED GLOBAL)
    set_target_properties(game_activity PROPERTIES IMPORTED_LOCATION ${library} INTERFACE_INCLUDE_DIRECTORIES ${module}/include)
    target_link_libraries(${core} PUBLIC game_activity android log)
    target_link_options(${player} PRIVATE "-Wl,-u,Java_com_google_androidgamesdk_GameActivity_initializeNativeCode" "-Wl,-u,Java_com_moravaengine_player_MoravaActivity_setSurfaceSize"
        "-Wl,-u,Java_com_moravaengine_player_MoravaActivity_gamepadsChanged"
        "-Wl,-u,Java_com_moravaengine_player_MoravaActivity_backPressed")
    set_target_properties(${player} PROPERTIES DEBUG_POSTFIX "") # (a library's setting gives Debug libraries a d at the end: the app loads it by its name)
endfunction()
