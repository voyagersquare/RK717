cmake_minimum_required(VERSION 3.22)
project(RK717 VERSION 6.1.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# statički MSVC runtime: RK-717.exe radi na čistom Windowsu bez Visual C++ redistributablea
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Lokalni JUCE: -DRK717_JUCE_PATH=..., inače se preuzima automatski.
set(RK717_JUCE_PATH "" CACHE PATH "Path to a local JUCE checkout (optional)")
if(RK717_JUCE_PATH)
    add_subdirectory(${RK717_JUCE_PATH} JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.4
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

juce_add_gui_app(RK717
    PRODUCT_NAME "RK-717"
    COMPANY_NAME "RK717"
    VERSION ${PROJECT_VERSION}
    ICON_BIG Resources/RK717Icon.png
    ICON_SMALL Resources/RK717Icon.png)

target_sources(RK717 PRIVATE
    Source/Main.cpp
    Source/MainComponent.cpp
    Source/Engine.cpp
    Source/Face.cpp
    Source/Storage.cpp
    Source/Dialogs.cpp
    Source/Tv.cpp
    Source/Mp3Writer.cpp
    Source/LoopbackCapture.cpp)

target_compile_definitions(RK717 PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:RK717,JUCE_PRODUCT_NAME>"
    JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:RK717,JUCE_VERSION>")

# ASIO (Windows): -DRK717_ASIO_SDK=<mapa Steinberg ASIO SDK-a, ona koja sadrži common/iasiodrv.h>.
# Bez SDK-a program i dalje radi s Windows Audio (WASAPI) i DirectSound.
set(RK717_ASIO_SDK "" CACHE PATH "Steinberg ASIO SDK folder (optional, Windows)")
if(WIN32 AND RK717_ASIO_SDK AND EXISTS "${RK717_ASIO_SDK}/common/iasiodrv.h")
    message(STATUS "RK-717: ASIO support enabled (${RK717_ASIO_SDK})")
    target_compile_definitions(RK717 PRIVATE JUCE_ASIO=1)
    target_include_directories(RK717 PRIVATE "${RK717_ASIO_SDK}/common")
else()
    message(STATUS "RK-717: ASIO support not enabled (no ASIO SDK given)")
endif()

# font Liberation Sans (SIL Open Font License, vidi Resources/LiberationSans-OFL.txt), ugrađen da izgled ne ovisi o sustavu
juce_add_binary_data(RK717Data SOURCES Resources/RK717Icon.png Resources/LiberationSans-Bold.ttf Resources/LiberationSans-Regular.ttf Resources/LiberationSans-Italic.ttf Resources/BrickWall.jpg Resources/CabinetMetal.jpg Resources/Scene.jpg Resources/Overlay.png)

target_link_libraries(RK717
    PRIVATE
        RK717Data
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# testovi audio jezgre bez sučelja: -DRK717_BUILD_TESTS=ON
option(RK717_BUILD_TESTS "Build the headless engine tests" OFF)
if(RK717_BUILD_TESTS)
    juce_add_console_app(RK717Tests PRODUCT_NAME "RK717Tests")
    target_sources(RK717Tests PRIVATE Tests/EngineTests.cpp Source/Engine.cpp Source/Storage.cpp Source/LoopbackCapture.cpp)
    target_compile_definitions(RK717Tests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_USE_MP3AUDIOFORMAT=1)
    target_include_directories(RK717Tests PRIVATE Source)
    target_link_libraries(RK717Tests PRIVATE juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags)
endif()
