cmake_minimum_required(VERSION 3.16)

# 可在仓库顶层一起构建（顶层自动发现 apps/ 下的应用），也可单独构建：
#   cmake -S apps/weather -B build-weather [-DCMAKE_TOOLCHAIN_FILE=...]
if(NOT TARGET phonesdk)
  project(weather LANGUAGES CXX)
  set(CMAKE_CXX_STANDARD 17)
  set(CMAKE_CXX_STANDARD_REQUIRED ON)
  set(CMAKE_AUTOMOC ON)
  set(CMAKE_AUTORCC ON)
  find_package(Qt5 5.15 REQUIRED COMPONENTS Gui Qml Quick)
  set(PHONE_SDK_DIR "${CMAKE_CURRENT_LIST_DIR}/../../sdk" CACHE PATH "Phone SDK source directory")
  add_subdirectory(${PHONE_SDK_DIR} phonesdk)
endif()

# 宿主机：apt install libssl-dev libqt5sql5-sqlite
find_package(Qt5 5.15 REQUIRED COMPONENTS Network Sql)
find_package(OpenSSL REQUIRED COMPONENTS Crypto)

add_library(weathercore STATIC
  src/city.cpp src/city.h
  src/citylistmodel.cpp src/citylistmodel.h
  src/citysearch.cpp src/citysearch.h
  src/citystore.cpp src/citystore.h
  src/citytemperatures.cpp src/citytemperatures.h
  src/condition.cpp src/condition.h
  src/credentials.cpp src/credentials.h
  src/currentweather.cpp src/currentweather.h
  src/dailyforecast.cpp src/dailyforecast.h
  src/jwtsigner.cpp src/jwtsigner.h
  src/mockdata.cpp src/mockdata.h
  src/qweatherclient.cpp src/qweatherclient.h
  src/refreshpolicy.h
  src/requestgate.cpp src/requestgate.h
  src/weathercontroller.cpp src/weathercontroller.h)
set_target_properties(weathercore PROPERTIES AUTOMOC ON)
target_include_directories(weathercore PUBLIC src)
target_link_libraries(weathercore PUBLIC Qt5::Core Qt5::Network Qt5::Sql PRIVATE OpenSSL::Crypto)

add_executable(weather main.cpp qml.qrc)
target_link_libraries(weather PRIVATE weathercore)

# 每次发布新版本：VERSION 按需改，VERSION_CODE 必须加 1（商店只比较 versionCode 判断有没有更新）
phone_add_app(weather
  ID com.xpang.weather
  NAME "天气"
  VERSION 1.0.1
  VERSION_CODE 2
  ICON ${CMAKE_CURRENT_SOURCE_DIR}/icon.png
  DESCRIPTION "实时天气和未来五天预报")

if(PHONE_BUILD_TESTS)
  enable_testing()
  find_package(Qt5 5.15 REQUIRED COMPONENTS Test)
  add_executable(tst_weather tests/tst_weather.cpp)
  target_include_directories(tst_weather PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../launcher/tests)
  target_compile_definitions(tst_weather PRIVATE WEATHER_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(tst_weather PRIVATE weathercore Qt5::Test OpenSSL::Crypto)
  add_test(NAME tst_weather COMMAND tst_weather)
endif()
