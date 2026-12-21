cmake_minimum_required(VERSION 3.24)
set(CMAKE_OSX_ARCHITECTURES arm64 CACHE STRING "" FORCE)
set(CMAKE_OSX_DEPLOYMENT_TARGET 13.0 CACHE STRING "")
project(BPAlign VERSION 0.1.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
include(FetchContent)
FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.14 GIT_SHALLOW TRUE)
FetchContent_Declare(ARA_SDK GIT_REPOSITORY https://github.com/Celemony/ARA_SDK.git
    GIT_TAG releases/2.3.0 GIT_SHALLOW TRUE SOURCE_SUBDIR none)
FetchContent_MakeAvailable(JUCE ARA_SDK)
juce_set_ara_sdk_path("${ara_sdk_SOURCE_DIR}")

add_library(timing STATIC src/Timing.cpp)
target_include_directories(timing PUBLIC src)
target_link_libraries(timing PUBLIC "-framework Accelerate")
target_compile_options(timing PRIVATE -Wall -Wextra)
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

enable_testing()
add_executable(checkTiming tests/Timing.cpp)
target_link_libraries(checkTiming PRIVATE timing)
add_test(NAME timing COMMAND checkTiming)

add_executable(checkHost tests/Host.cpp
    "${juce_SOURCE_DIR}/modules/juce_audio_plugin_client/juce_audio_plugin_client_ARA.cpp")
target_include_directories(checkHost PRIVATE $<TARGET_PROPERTY:BPAlign,INCLUDE_DIRECTORIES>)
target_compile_definitions(checkHost PRIVATE $<TARGET_PROPERTY:BPAlign,COMPILE_DEFINITIONS>)
target_link_libraries(checkHost PRIVATE BPAlign timing)
add_test(NAME host COMMAND checkHost)
