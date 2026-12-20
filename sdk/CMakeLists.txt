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

# 系统服务客户端：有 QtRemoteObjects 时用 repc 生成 replica；没有时 Phone::System 是桩，调用一律失败。
target_sources(phonesdk PRIVATE include/phone/system.h src/system.cpp)
find_package(Qt5 5.15 QUIET COMPONENTS RemoteObjects)
if(Qt5RemoteObjects_FOUND)
  qt5_generate_repc(PHONESDK_REP_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/ipc/phonesystem.rep REPLICA)
  target_sources(phonesdk PRIVATE ${PHONESDK_REP_SOURCES})
  target_include_directories(phonesdk PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
  target_link_libraries(phonesdk PUBLIC Qt5::RemoteObjects)
  target_compile_definitions(phonesdk PRIVATE PHONE_SDK_HAVE_IPC)
endif()
set_target_properties(phonesdk PROPERTIES AUTOMOC ON AUTORCC ON)

include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/PhoneApp.cmake)
