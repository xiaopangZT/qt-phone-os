cmake_minimum_required(VERSION 3.16)

# 可在仓库顶层一起构建（顶层自动发现 apps/ 下的应用），也可单独构建：
#   cmake -S apps/settings -B build-settings [-DCMAKE_TOOLCHAIN_FILE=...]
if(NOT TARGET phonesdk)
  project(settings LANGUAGES CXX)
  set(CMAKE_CXX_STANDARD 17)
  set(CMAKE_CXX_STANDARD_REQUIRED ON)
  set(CMAKE_AUTOMOC ON)
  set(CMAKE_AUTORCC ON)
  find_package(Qt5 5.15 REQUIRED COMPONENTS Gui Qml Quick)
  set(PHONE_SDK_DIR "${CMAKE_CURRENT_LIST_DIR}/../../sdk" CACHE PATH "Phone SDK source directory")
  add_subdirectory(${PHONE_SDK_DIR} phonesdk)
endif()

set(SETTINGS_VERSION 1.0.1)

# 直接访问系统能力（ADR 0010），依赖板子根文件系统里的这三个库
# 宿主机：apt install libwpa-client-dev libpulse-dev libasound2-dev
find_path(WPA_CLIENT_INCLUDE_DIR wpa_ctrl.h REQUIRED)
find_library(WPA_CLIENT_LIBRARY wpa_client REQUIRED)
find_library(PULSE_LIBRARY pulse REQUIRED)
find_library(ASOUND_LIBRARY asound REQUIRED)

# 头像：assets/local/avatar.png 存在时用它（不进 git），否则用占位图
file(GLOB local_avatar CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/assets/local/avatar.png")
if(local_avatar)
  set(SETTINGS_AVATAR "${local_avatar}")
else()
  set(SETTINGS_AVATAR "${CMAKE_CURRENT_SOURCE_DIR}/assets/avatar-placeholder.png")
endif()
configure_file(avatar.qrc.in "${CMAKE_CURRENT_BINARY_DIR}/avatar.qrc" @ONLY)

add_library(settingscore STATIC
  src/audiocontrol.cpp src/audiocontrol.h
  src/bootrestore.cpp src/bootrestore.h
  src/brightnesscontrol.cpp src/brightnesscontrol.h
  src/netinfo.cpp src/netinfo.h
  src/networklistmodel.cpp src/networklistmodel.h
  src/wifimanager.cpp src/wifimanager.h
  src/wifiparser.cpp src/wifiparser.h
  src/wpaclient.cpp src/wpaclient.h)
set_target_properties(settingscore PROPERTIES AUTOMOC ON)
target_include_directories(settingscore PUBLIC src PRIVATE ${WPA_CLIENT_INCLUDE_DIR})
target_link_libraries(settingscore PUBLIC Qt5::Core ${WPA_CLIENT_LIBRARY} ${PULSE_LIBRARY} ${ASOUND_LIBRARY})

add_executable(settings main.cpp qml.qrc "${CMAKE_CURRENT_BINARY_DIR}/avatar.qrc")
target_link_libraries(settings PRIVATE settingscore)
target_compile_definitions(settings PRIVATE SETTINGS_VERSION="${SETTINGS_VERSION}")

# 真板子访问真实硬件；宿主机用进程内的假 wpa_supplicant 和假背光目录
if(CMAKE_CROSSCOMPILING)
  target_compile_definitions(settings PRIVATE SETTINGS_REAL_BOARD)
else()
  target_sources(settings PRIVATE src/fakesupplicant.cpp src/fakesupplicant.h)
endif()

# 每次发布新版本：VERSION 按需改，VERSION_CODE 必须加 1（商店只比较 versionCode 判断有没有更新）
phone_add_app(settings
  ID com.xpang.settings
  NAME "设置"
  VERSION ${SETTINGS_VERSION}
  VERSION_CODE 2
  ICON ${CMAKE_CURRENT_SOURCE_DIR}/icon.png
  DESCRIPTION "WLAN、声音和显示设置")

if(PHONE_BUILD_TESTS)
  enable_testing()
  find_package(Qt5 5.15 REQUIRED COMPONENTS Test)
  add_executable(tst_settings tests/tst_settings.cpp src/fakesupplicant.cpp src/fakesupplicant.h)
  target_link_libraries(tst_settings PRIVATE settingscore Qt5::Test)
  add_test(NAME tst_settings COMMAND tst_settings)
  # 真机检查工具，不进 ctest：在板子上手动运行，见 README.md
  add_executable(settings_boardcheck tests/boardcheck.cpp)
  target_link_libraries(settings_boardcheck PRIVATE settingscore)
endif()
