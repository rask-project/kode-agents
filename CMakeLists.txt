cmake_minimum_required(VERSION 3.21)

project(kode-plugin-agents VERSION 0.1.0 LANGUAGES CXX OBJCXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(Qt6 6.12 REQUIRED COMPONENTS Core Gui Network Qml Quick Svg Test)
qt_standard_project_setup(REQUIRES 6.12)

# Kode's SDK: KodeSdk_DIR its release's lib/cmake/KodeSdk (tools/fetch-sdk.sh),
# or a Kode build's sdk/.
find_package(KodeSdk 1.18 REQUIRED)

# What the tests reach without Kode: the registry's JSON.
add_library(agents_core STATIC
    # src
    src/AgentConfig.h
    src/AgentConfig.cpp
    src/ClientFiles.h
    src/ClientFiles.cpp
    src/Elicitation.h
    src/Elicitation.cpp
    src/McpAuth.h
    src/McpAuth.cpp
    src/McpServers.h
    src/McpServers.cpp
    src/PromptContext.h
    src/PromptContext.cpp
    src/Registry.h
    src/Registry.cpp
    src/SessionList.h
    src/SessionList.cpp
    src/SessionOptions.h
    src/SessionOptions.cpp
    src/SignIn.h
    src/SignIn.cpp
    src/Transcript.h
    src/Transcript.cpp
)
target_include_directories(agents_core PUBLIC src)
target_link_libraries(agents_core PUBLIC Qt6::Core)
set_target_properties(agents_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
# Its types' members for the module's QML (Chat.transcript's find, A14).
qt_extract_metatypes(agents_core)

# Laid out in build/plugin as Kode loads it (kode --plugin-folder build/plugin);
# package-plugin makes its zip.
kode_add_plugin(kodeplugin_agents
    MANIFEST kode-plugin.json
    QML_FILES
        # qml
        qml/AgentIcon.qml
        qml/AgentPage.qml
        qml/CloseMark.qml
        qml/Conversation.qml
        qml/ElicitationCard.qml
        qml/FrameStack.qml
        qml/McpServersPage.qml
        qml/Service.qml
        qml/SettingsPage.qml
    SOURCES
        # src
        src/AgentRegistry.h
        src/AgentRegistry.cpp
        src/AgentConnection.h
        src/AgentConnection.cpp
        src/BinaryInstall.h
        src/BinaryInstall.cpp
        src/Chat.h
        src/Chat.cpp
        src/ChatTabs.h
        src/ChatTabs.cpp
        src/Terminal.h
        src/Terminal.cpp
        src/Media.h
        src/Media.cpp
        src/VideoFrames.h
        src/VideoFrames.mm
        src/McpServerList.h
        src/McpServerList.cpp
        src/McpSignIn.h
        src/McpSignIn.cpp
        src/McpTokens.h
        src/McpTokens.cpp
        src/Chats.h
        src/Chats.cpp
        src/ConfiguredAgents.h
        src/ConfiguredAgents.cpp
)
# QtSvg: renders the registry's SVG icons into the PNGs the listing shows
# (Kode embeds the library; Quick's Image reads PNG without a plugin).
target_link_libraries(kodeplugin_agents PRIVATE agents_core Qt6::Network Qt6::Svg "-framework AVFoundation" "-framework CoreMedia" "-framework CoreGraphics")
# A video's frames (VideoFrames.mm).
set_source_files_properties(src/VideoFrames.mm PROPERTIES COMPILE_OPTIONS -fobjc-arc)

foreach(target agents_core kodeplugin_agents)
    target_compile_options(${target} PRIVATE -fno-exceptions -Wall -Wextra)
endforeach()

enable_testing()
add_subdirectory(tests)