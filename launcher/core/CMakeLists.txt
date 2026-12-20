# Launcher 核心库：不依赖 QML、不依赖合成器，所有可测业务逻辑放这里。
add_library(phonecore STATIC
  phoneconfig.h phoneconfig.cpp
  appmanifest.h appmanifest.cpp
  appregistry.h appregistry.cpp
  processlauncher.h processlauncher.cpp
  rotatinglog.h rotatinglog.cpp
  boardstatus.h boardstatus.cpp
  applifecycle.h applifecycle.cpp
  tarindex.h tarindex.cpp
  packageinstaller.h packageinstaller.cpp
  packagemanager.h packagemanager.cpp
  storeclient.h storeclient.cpp
)
target_include_directories(phonecore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(phonecore PUBLIC PHONE_SYSTEM_VERSION=${PHONE_SYSTEM_VERSION} PHONE_VERSION="${PROJECT_VERSION}")
find_package(ZLIB REQUIRED)
target_link_libraries(phonecore PUBLIC Qt5::Core Qt5::Network PRIVATE ZLIB::ZLIB)

# 系统服务（QtRemoteObjects 服务端），接口定义和 SDK 共用一份 .rep。
if(Qt5RemoteObjects_FOUND)
  qt5_generate_repc(PHONECORE_REP_SOURCES ${PROJECT_SOURCE_DIR}/sdk/ipc/phonesystem.rep SOURCE)
  target_sources(phonecore PRIVATE systemservice.h systemservice.cpp ${PHONECORE_REP_SOURCES})
  target_include_directories(phonecore PUBLIC ${CMAKE_CURRENT_BINARY_DIR})
  target_link_libraries(phonecore PUBLIC Qt5::RemoteObjects)
  target_compile_definitions(phonecore PUBLIC PHONE_HAVE_IPC)
endif()
