cmake_minimum_required(VERSION 3.24)
if(CMAKE_HOST_APPLE)
    set(CMAKE_OSX_ARCHITECTURES arm64 CACHE STRING "" FORCE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET 13.0 CACHE STRING "")
endif()
set(BP_VERSION "1.0.0" CACHE STRING "BP Align version")
project(BPAlign VERSION ${BP_VERSION} LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    add_compile_options(/utf-8 /bigobj)
endif()
include(FetchContent)
FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.14 GIT_SHALLOW TRUE)
FetchContent_Declare(ARA_SDK GIT_REPOSITORY https://github.com/Celemony/ARA_SDK.git
    GIT_TAG releases/2.3.0 GIT_SHALLOW TRUE SOURCE_SUBDIR none)
FetchContent_MakeAvailable(JUCE ARA_SDK)
juce_set_ara_sdk_path("${ara_sdk_SOURCE_DIR}")

add_library(timing STATIC src/Timing.cpp)
target_include_directories(timing PUBLIC src)
if(APPLE)
    target_compile_definitions(timing PRIVATE BP_ALIGN_ACCELERATE=1)
    target_link_libraries(timing PRIVATE "-framework Accelerate")
endif()
if(NOT MSVC)
    target_compile_options(timing PRIVATE -Wall -Wextra)
endif()

juce_add_plugin(BPAlign
    COMPANY_NAME "Blind Producers" PRODUCT_NAME "BP Align"
    PLUGIN_MANUFACTURER_CODE BlPr PLUGIN_CODE BpAl
    BUNDLE_ID com.blindproducers.bpalign
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE IS_ARA_EFFECT TRUE FORMATS VST3 VST3_CATEGORIES Fx Tools
    COPY_PLUGIN_AFTER_BUILD FALSE)
target_sources(BPAlign PRIVATE src/Plugin.cpp src/Editor.cpp)
target_compile_definitions(BPAlign PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(BPAlign PRIVATE timing juce::juce_audio_processors juce::juce_audio_formats
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

if(APPLE)
    # JUCE writes moduleinfo.json after signing. Seal the completed bundle.
    add_custom_command(TARGET BPAlign_VST3 POST_BUILD
        COMMAND /usr/bin/codesign --force --sign - "$<TARGET_BUNDLE_DIR:BPAlign_VST3>"
        COMMAND /usr/bin/codesign --verify --strict "$<TARGET_BUNDLE_DIR:BPAlign_VST3>"
        VERBATIM)
elseif(WIN32)
    include(third_party/nvda_controller/client.cmake)
    target_sources(BPAlign PRIVATE src/WindowsAnnouncements.cpp)
    target_link_libraries(BPAlign PRIVATE nvda_client UIAutomationCore oleaut32)
endif()

enable_testing()
add_executable(checkTiming tests/Timing.cpp)
target_link_libraries(checkTiming PRIVATE timing)
add_test(NAME timing COMMAND checkTiming)

add_executable(checkHost tests/Host.cpp
    "${juce_SOURCE_DIR}/modules/juce_audio_plugin_client/juce_audio_plugin_client_ARA.cpp")
target_include_directories(checkHost PRIVATE $<TARGET_PROPERTY:BPAlign,INCLUDE_DIRECTORIES>)
target_compile_definitions(checkHost PRIVATE $<TARGET_PROPERTY:BPAlign,COMPILE_DEFINITIONS>)
target_link_libraries(checkHost PRIVATE BPAlign timing)
if(WIN32)
    target_sources(checkHost PRIVATE tests/WindowsAccessibility.cpp)
    target_link_libraries(checkHost PRIVATE nvda_client)
endif()
add_test(NAME host COMMAND checkHost)

option(BP_BUILD_VALIDATOR "Build Steinberg's VST3 validator for installer tests" OFF)
if(BP_BUILD_VALIDATOR)
    set(SMTG_ENABLE_VST3_PLUGIN_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(SMTG_ENABLE_VST3_HOSTING_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(SMTG_ENABLE_VSTGUI_SUPPORT OFF CACHE BOOL "" FORCE)
    set(SMTG_CREATE_PLUGIN_LINK OFF CACHE BOOL "" FORCE)
    set(SMTG_CREATE_MODULE_INFO OFF CACHE BOOL "" FORCE)
    set(SMTG_RUN_VST_VALIDATOR OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(steinberg
        GIT_REPOSITORY https://github.com/steinbergmedia/vst3sdk.git
        GIT_TAG v3.8.0_build_66 GIT_SHALLOW TRUE
        GIT_SUBMODULES base cmake pluginterfaces public.sdk
        GIT_SUBMODULES_RECURSE FALSE)
    FetchContent_MakeAvailable(steinberg)
endif()
