cmake_minimum_required(VERSION 3.16)

# 可在仓库顶层一起构建，也可单独构建：cmake -S apps/hello -B build-hello [-DCMAKE_TOOLCHAIN_FILE=...]
if(NOT TARGET phonesdk)
  project(hello LANGUAGES CXX)
  set(CMAKE_CXX_STANDARD 17)
  set(CMAKE_CXX_STANDARD_REQUIRED ON)
  set(CMAKE_AUTOMOC ON)
  set(CMAKE_AUTORCC ON)
  find_package(Qt5 5.15 REQUIRED COMPONENTS Gui Qml Quick)
  set(PHONE_SDK_DIR "${CMAKE_CURRENT_LIST_DIR}/../../sdk" CACHE PATH "Phone SDK source directory")
  add_subdirectory(${PHONE_SDK_DIR} phonesdk)
endif()

add_executable(hello main.cpp qml.qrc)

phone_add_app(hello
  ID com.xpang.hello
  NAME "Hello"
  VERSION 1.1.0
  VERSION_CODE 4
  ICON ${CMAKE_CURRENT_SOURCE_DIR}/icon.png
  DESCRIPTION "示例应用：验证启动、窗口、软键盘")
