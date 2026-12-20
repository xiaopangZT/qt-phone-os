add_executable(launcher
  main.cpp
  qml/qml.qrc
)
target_link_libraries(launcher PRIVATE phonecore Qt5::Gui Qt5::Network Qt5::Qml Qt5::Quick)
# 板级状态：交叉编译（真板子）读 sysfs，宿主机仿真用假数据
if(CMAKE_CROSSCOMPILING)
  target_compile_definitions(launcher PRIVATE PHONE_BOARD_SYSFS)
endif()

install(TARGETS launcher RUNTIME DESTINATION bin)
