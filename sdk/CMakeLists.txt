# libphone-sdk：静态链接进每个应用，应用除系统 Qt 外不依赖其他共享库。
add_library(phonesdk STATIC
  include/phone/application.h
  src/application.cpp
  src/crashhandler.h
  src/crashhandler.cpp
  qml/phonesdk.qrc
)
target_include_directories(phonesdk PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(phonesdk PUBLIC Qt5::Gui Qt5::Qml Qt5::Quick)
set_target_properties(phonesdk PROPERTIES AUTOMOC ON AUTORCC ON)

include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/PhoneApp.cmake)
