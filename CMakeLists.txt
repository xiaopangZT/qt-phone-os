cmake_minimum_required(VERSION 3.16)
project(phone VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

# 系统版本号：manifest.minSystemVersion 与之比较
set(PHONE_SYSTEM_VERSION 1)

option(PHONE_BUILD_TESTS "Build unit tests" ON)
option(PHONE_BUILD_APPS "Build example apps under apps/" ON)

find_package(Qt5 5.15 REQUIRED COMPONENTS Core Gui Network Qml Quick)

add_subdirectory(sdk)
add_subdirectory(launcher)
if(PHONE_BUILD_APPS)
  add_subdirectory(apps/hello)
endif()

if(PHONE_BUILD_TESTS)
  enable_testing()
  find_package(Qt5 5.15 REQUIRED COMPONENTS Test)
  add_subdirectory(launcher/tests)
endif()

install(FILES deploy/phone.conf DESTINATION share RENAME phone.conf.default)
install(FILES deploy/eglfs-kms.json DESTINATION share)
