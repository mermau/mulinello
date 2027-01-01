cmake_minimum_required(VERSION 3.22)

# Universal binary (Apple Silicon + Intel) su macOS
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "")
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")

project(Mulinello VERSION 1.0.1 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release)
endif()

option(MUL_BUILD_PLUGIN "Compila il plugin" ON)
option(MUL_BUILD_TESTS "Compila i test del motore" ON)
option(MUL_BUILD_SNAPSHOT "Compila lo strumento icona/screenshot" OFF)
option(MUL_BUILD_PROCESSOR_TEST "Compila il test del processore" OFF)

# Test del motore e del Telaio (senza JUCE)
if(MUL_BUILD_TESTS)
    add_executable(dsp_test tests/dsp_test.cpp)
    target_include_directories(dsp_test PRIVATE Source tests)
endif()

if(MUL_BUILD_PLUGIN OR MUL_BUILD_SNAPSHOT OR MUL_BUILD_PROCESSOR_TEST)
    # JUCE: usa una copia locale se indicata (-DJUCE_DIR=...), altrimenti la scarica
    set(JUCE_DIR "" CACHE PATH "Cartella di JUCE (opzionale)")
    if(JUCE_DIR)
        add_subdirectory(${JUCE_DIR} JUCE)
    else()
        include(FetchContent)
        FetchContent_Declare(JUCE
            GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
            GIT_TAG 8.0.4
            GIT_SHALLOW TRUE)
        FetchContent_MakeAvailable(JUCE)
    endif()

    juce_add_binary_data(MulinelloData SOURCES
        resources/samples/01.wav resources/samples/02.wav resources/samples/03.wav resources/samples/04.wav
        resources/samples/05.wav resources/samples/06.wav resources/samples/07.wav resources/samples/08.wav
        resources/samples/09.wav resources/samples/10.wav resources/samples/11.wav resources/samples/12.wav
        resources/weave/tube.wav resources/weave/forest.wav resources/weave/bells.wav resources/weave/keys.wav)

    set(MUL_SOURCES Source/PluginProcessor.cpp Source/PluginEditor.cpp Source/TelaioPlayer.cpp
        Source/ui/LoopPage.cpp Source/ui/TelaioPage.cpp)
    set(MUL_LIBS MulinelloData juce::juce_audio_utils)
endif()

if(MUL_BUILD_PLUGIN)
    set(MUL_ICON "")
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/resources/icon.png")
        set(MUL_ICON ICON_BIG resources/icon.png)
    endif()
    juce_add_plugin(Mulinello
        COMPANY_NAME "Collateral Effects"
        BUNDLE_ID com.collateraleffects.mulinello
        PLUGIN_MANUFACTURER_CODE Clfx
        PLUGIN_CODE Muli
        PRODUCT_NAME "MULINELLO"
        FORMATS VST3 AU Standalone
        IS_SYNTH FALSE
        NEEDS_MIDI_INPUT TRUE          # riceve i CC dalla tastiera controller
        NEEDS_MIDI_OUTPUT FALSE
        IS_MIDI_EFFECT FALSE
        AU_MAIN_TYPE kAudioUnitType_Effect   # AU standard ("aufx"): va negli slot Audio FX di Logic
        VST3_CATEGORIES Fx Delay Sampler
        EDITOR_WANTS_KEYBOARD_FOCUS FALSE
        ${MUL_ICON}
        MICROPHONE_PERMISSION_ENABLED TRUE        # macOS: senza, la Standalone riceve solo silenzio
        MICROPHONE_PERMISSION_TEXT "MULINELLO registra i loop dall'ingresso della scheda audio."
        COPY_PLUGIN_AFTER_BUILD TRUE)

    target_sources(Mulinello PRIVATE ${MUL_SOURCES})
    target_compile_definitions(Mulinello PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0)
    target_link_libraries(Mulinello
        PRIVATE ${MUL_LIBS}
        PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)
endif()

# Strumenti: screenshot e test del processore
foreach(tool mul_snapshot processor_test)
    if((tool STREQUAL "mul_snapshot" AND MUL_BUILD_SNAPSHOT) OR (tool STREQUAL "processor_test" AND MUL_BUILD_PROCESSOR_TEST))
        juce_add_console_app(${tool} PRODUCT_NAME "${tool}")
        if(tool STREQUAL "mul_snapshot")
            target_sources(${tool} PRIVATE tools/snapshot.cpp ${MUL_SOURCES})
        else()
            target_sources(${tool} PRIVATE tools/processor_test.cpp ${MUL_SOURCES})
        endif()
        target_compile_definitions(${tool} PRIVATE JucePlugin_Name="MULINELLO" JUCE_MODAL_LOOPS_PERMITTED=1
            JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
        target_link_libraries(${tool} PRIVATE ${MUL_LIBS}
            PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
    endif()
endforeach()
