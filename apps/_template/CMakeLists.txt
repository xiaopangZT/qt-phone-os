cmake_minimum_required(VERSION 3.16)

# 可在仓库顶层一起构建（顶层自动发现 apps/ 下的应用），也可单独构建：
#   cmake -S apps/<目录> -B build-<目录> [-DCMAKE_TOOLCHAIN_FILE=...]
if(NOT TARGET phonesdk)
  project(apptemplate LANGUAGES CXX)
  set(CMAKE_CXX_STANDARD 17)
  set(CMAKE_CXX_STANDARD_REQUIRED ON)
  set(CMAKE_AUTOMOC ON)
  set(CMAKE_AUTORCC ON)
  find_package(Qt5 5.15 REQUIRED COMPONENTS Gui Qml Quick)
  set(PHONE_SDK_DIR "${CMAKE_CURRENT_LIST_DIR}/../../sdk" CACHE PATH "Phone SDK source directory")
  add_subdirectory(${PHONE_SDK_DIR} phonesdk)
endif()

add_executable(apptemplate
  main.cpp
  notestore.cpp notestore.h
  qml.qrc)

# 每次发布新版本：VERSION 按需改，VERSION_CODE 必须加 1（商店只比较 versionCode 判断有没有更新）
phone_add_app(apptemplate
  ID com.example.apptemplate
  NAME "App Template"
  VERSION 1.0.0
  VERSION_CODE 1
  ICON ${CMAKE_CURRENT_SOURCE_DIR}/icon.png
  DESCRIPTION "App Template")
