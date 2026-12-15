qt_add_executable(tst_registry tst_registry.cpp)
target_link_libraries(tst_registry PRIVATE agents_core Qt6::Test)
target_compile_options(tst_registry PRIVATE -fno-exceptions)
add_test(NAME tst_registry COMMAND tst_registry)
set_tests_properties(tst_registry PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
qt_add_executable(tst_agentconfig tst_agentconfig.cpp)
target_link_libraries(tst_agentconfig PRIVATE agents_core Qt6::Test)
target_compile_options(tst_agentconfig PRIVATE -fno-exceptions)
add_test(NAME tst_agentconfig COMMAND tst_agentconfig)
set_tests_properties(tst_agentconfig PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(tst_transcript tst_transcript.cpp)
target_link_libraries(tst_transcript PRIVATE agents_core Qt6::Test)
target_compile_options(tst_transcript PRIVATE -fno-exceptions)
add_test(NAME tst_transcript COMMAND tst_transcript)
set_tests_properties(tst_transcript PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The Chat against a stand-in agent (acp-standin), through a Host running programs here.
qt_add_executable(acp-standin acp-standin.cpp)
target_link_libraries(acp-standin PRIVATE Qt6::Core)
set_target_properties(acp-standin PROPERTIES MACOSX_BUNDLE OFF)

qt_add_executable(tst_chat tst_chat.cpp ../src/AgentConnection.h ../src/AgentConnection.cpp ../src/BinaryInstall.h ../src/BinaryInstall.cpp ../src/Chat.h ../src/Chat.cpp
    ../src/ChatTabs.h ../src/ChatTabs.cpp ../src/Chats.h ../src/Chats.cpp ../src/Terminal.h ../src/Terminal.cpp ../src/Media.h ../src/Media.cpp
    ../src/VideoFrames.h ../src/VideoFrames.mm ../src/McpTokens.h ../src/McpTokens.cpp)
target_link_libraries(tst_chat PRIVATE agents_core KodeSdk::Sdk Qt6::Gui Qt6::Qml Qt6::Test "-framework AVFoundation"
    "-framework CoreMedia" "-framework CoreGraphics")
target_compile_definitions(tst_chat PRIVATE STANDIN="$<TARGET_FILE:acp-standin>" CLIP="${CMAKE_CURRENT_SOURCE_DIR}/clip.mov")
target_compile_options(tst_chat PRIVATE -fno-exceptions)
set_source_files_properties(../src/VideoFrames.mm PROPERTIES COMPILE_OPTIONS -fobjc-arc)
add_dependencies(tst_chat acp-standin)
add_test(NAME tst_chat COMMAND tst_chat)
set_tests_properties(tst_chat PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(tst_sessionoptions tst_sessionoptions.cpp)
target_link_libraries(tst_sessionoptions PRIVATE agents_core Qt6::Test)
target_compile_options(tst_sessionoptions PRIVATE -fno-exceptions)
add_test(NAME tst_sessionoptions COMMAND tst_sessionoptions)
set_tests_properties(tst_sessionoptions PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(tst_clientfiles tst_clientfiles.cpp)
target_link_libraries(tst_clientfiles PRIVATE agents_core Qt6::Test)
target_compile_options(tst_clientfiles PRIVATE -fno-exceptions)
add_test(NAME tst_clientfiles COMMAND tst_clientfiles)
set_tests_properties(tst_clientfiles PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
