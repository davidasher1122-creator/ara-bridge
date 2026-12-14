cmake_minimum_required(VERSION 3.22)
project(ARABridge VERSION 0.4.0 LANGUAGES C CXX OBJC OBJCXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "Target architecture" FORCE)
set(CMAKE_OSX_DEPLOYMENT_TARGET "13.0" CACHE STRING "Minimum macOS deployment version" FORCE)

# Import JUCE and point it to Celemony's ARA_SDK
add_subdirectory(third_party/JUCE)
juce_set_ara_sdk_path("${CMAKE_CURRENT_SOURCE_DIR}/third_party/ARA_SDK")

# ==============================================================================
# Core ARA Bridge AUv2 + Standalone Plugin
# ==============================================================================
juce_add_plugin(ARABridge
    PRODUCT_NAME                "ARA Bridge"
    COMPANY_NAME                "ARABridge"
    BUNDLE_ID                   "org.arabridge.ARABridge"
    PLUGIN_MANUFACTURER_CODE    ARBr
    PLUGIN_CODE                 ARBg
    FORMATS                     AU Standalone
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            FALSE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD     TRUE
    AU_MAIN_TYPE                kAudioUnitType_Effect
    MICROPHONE_PERMISSION_ENABLED FALSE
)

juce_generate_juce_header(ARABridge)

target_sources(ARABridge PRIVATE
    src/TransportBridge.h
    src/ARAHostEngine.h
    src/ARAHostEngine.cpp
    src/PluginProcessor.h
    src/PluginProcessor.cpp
    src/PluginEditor.h
    src/PluginEditor.cpp
)

target_compile_definitions(ARABridge PUBLIC
    JUCE_PLUGINHOST_VST3=1
    JUCE_PLUGINHOST_ARA=1
    JUCE_PLUGINHOST_AU=0
    JUCE_PLUGINHOST_VST=0
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_MODAL_LOOPS_PERMITTED=0
    JUCE_SILENCE_XCODE_15_LINKER_WARNING=1
)

target_link_libraries(ARABridge PRIVATE
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_audio_formats
    juce::juce_gui_extra
    juce_ara_sdk
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags
)

# ==============================================================================
# CLI Smoke Test for verifying ARA2 hosting of Melodyne / RePitch / VocAlign
# ==============================================================================
juce_add_console_app(ARASmokeTest
    PRODUCT_NAME "ARASmokeTest"
)

juce_generate_juce_header(ARASmokeTest)

target_sources(ARASmokeTest PRIVATE
    src/ARAHostEngine.h
    src/ARAHostEngine.cpp
    src/SmokeTestMain.cpp
)

target_compile_definitions(ARASmokeTest PUBLIC
    JUCE_PLUGINHOST_VST3=1
    JUCE_PLUGINHOST_ARA=1
    JUCE_PLUGINHOST_AU=0
    JUCE_PLUGINHOST_VST=0
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_SILENCE_XCODE_15_LINKER_WARNING=1
)

target_link_libraries(ARASmokeTest PRIVATE
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_audio_formats
    juce_ara_sdk
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags
)

# ==============================================================================
# ARA Bridge Helper App (Shift+W External Audio Editor + CoreMIDI MMC Transport)
# ==============================================================================
juce_add_gui_app(ARABridgeHelper
    PRODUCT_NAME        "ARA Bridge Helper"
    COMPANY_NAME        "ARABridge"
    BUNDLE_ID           "org.arabridge.ARABridgeHelper"
    DOCUMENT_EXTENSIONS wav aif aiff caf flac mp3 m4a
    PLIST_TO_MERGE      "<plist><dict><key>LSUIElement</key><true/></dict></plist>"
)

juce_generate_juce_header(ARABridgeHelper)

target_sources(ARABridgeHelper PRIVATE
    src/TransportBridge.h
    src/HelperMenuBar.h
    src/HelperMenuBar.mm
    src/HelperMain.cpp
)

set_source_files_properties(src/HelperMenuBar.mm PROPERTIES COMPILE_FLAGS "-fobjc-arc")

target_compile_definitions(ARABridgeHelper PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_SILENCE_XCODE_15_LINKER_WARNING=1
)

target_link_libraries(ARABridgeHelper PRIVATE
    juce::juce_audio_devices
    juce::juce_gui_extra
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags
)

add_custom_command(TARGET ARABridgeHelper POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E rm -rf "/Applications/ARA Bridge Helper.app"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "$<TARGET_BUNDLE_DIR:ARABridgeHelper>"
        "/Applications/ARA Bridge Helper.app"
    COMMAND codesign --force --deep --sign - "/Applications/ARA Bridge Helper.app"
    COMMAND /System/Library/Frameworks/CoreServices.framework/Frameworks/LaunchServices.framework/Support/lsregister -f "/Applications/ARA Bridge Helper.app"
    COMMENT "Installing, signing, and registering ARA Bridge Helper.app in /Applications/"
)
