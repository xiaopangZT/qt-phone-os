cmake_minimum_required(VERSION 3.16)

# 可在仓库顶层一起构建（顶层自动发现 apps/ 下的应用），也可单独构建：
#   cmake -S apps/assistant -B build-assistant [-DCMAKE_TOOLCHAIN_FILE=...]
if(NOT TARGET phonesdk)
  project(assistant LANGUAGES CXX)
  set(CMAKE_CXX_STANDARD 17)
  set(CMAKE_CXX_STANDARD_REQUIRED ON)
  set(CMAKE_AUTOMOC ON)
  set(CMAKE_AUTORCC ON)
  find_package(Qt5 5.15 REQUIRED COMPONENTS Gui Qml Quick)
  set(PHONE_SDK_DIR "${CMAKE_CURRENT_LIST_DIR}/../../sdk" CACHE PATH "Phone SDK source directory")
  add_subdirectory(${PHONE_SDK_DIR} phonesdk)
endif()

set(ASSISTANT_VERSION 1.0.1)

# 宿主机：apt install libopus-dev libqt5websockets5-dev libpulse-dev libasound2-dev
find_package(Qt5 5.15 REQUIRED COMPONENTS Network WebSockets)
find_path(OPUS_INCLUDE_DIR opus/opus.h REQUIRED)
find_library(OPUS_LIBRARY opus REQUIRED)
find_library(PULSE_LIBRARY pulse REQUIRED)
find_library(ASOUND_LIBRARY asound REQUIRED)

add_library(assistantcore STATIC
  src/appsettings.cpp src/appsettings.h
  src/audioio.cpp src/audioio.h
  src/backend.cpp src/backend.h
  src/boardio.h src/realboardio.cpp src/fakeboardio.cpp
  src/chatmodel.cpp src/chatmodel.h
  src/mcpserver.cpp src/mcpserver.h
  src/mockbackend.cpp src/mockbackend.h
  src/opuscodec.cpp src/opuscodec.h
  src/otaclient.cpp src/otaclient.h
  src/peripheral.cpp src/peripheral.h
  src/peripheralmanager.cpp src/peripheralmanager.h
  src/pinmap.cpp src/pinmap.h
  src/voicebackend.cpp src/voicebackend.h
  src/xiaozhiclient.cpp src/xiaozhiclient.h)
set_target_properties(assistantcore PROPERTIES AUTOMOC ON)
target_include_directories(assistantcore PUBLIC src PRIVATE ${OPUS_INCLUDE_DIR})
target_link_libraries(assistantcore PUBLIC Qt5::Core Qt5::Network Qt5::WebSockets ${OPUS_LIBRARY} ${PULSE_LIBRARY} ${ASOUND_LIBRARY})

add_executable(assistant main.cpp qml.qrc)
target_link_libraries(assistant PRIVATE assistantcore)
target_compile_definitions(assistant PRIVATE ASSISTANT_VERSION="${ASSISTANT_VERSION}")

# 真板子访问真实硬件；宿主机的外设是假的，默认用模拟后端
if(CMAKE_CROSSCOMPILING)
  target_compile_definitions(assistant PRIVATE ASSISTANT_REAL_BOARD)
endif()

# 每次发布新版本：VERSION 按需改，VERSION_CODE 必须加 1（商店只比较 versionCode 判断有没有更新）
phone_add_app(assistant
  ID com.xpang.assistant
  NAME "语音助手"
  VERSION ${ASSISTANT_VERSION}
  VERSION_CODE 2
  ICON ${CMAKE_CURRENT_SOURCE_DIR}/icon.png
  DESCRIPTION "按住说话，控制开发板外设")

if(PHONE_BUILD_TESTS)
  enable_testing()
  find_package(Qt5 5.15 REQUIRED COMPONENTS Test)
  add_executable(tst_assistant tests/tst_assistant.cpp)
  target_include_directories(tst_assistant PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../launcher/tests)
  target_link_libraries(tst_assistant PRIVATE assistantcore Qt5::Test)
  add_test(NAME tst_assistant COMMAND tst_assistant)
  # 真机检查工具，不进 ctest：在板子上手动运行，见 README.md
  add_executable(assistant_boardcheck tests/boardcheck.cpp)
  target_link_libraries(assistant_boardcheck PRIVATE assistantcore)
endif()
