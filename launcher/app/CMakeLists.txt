add_executable(launcher
  main.cpp
  qml/qml.qrc
)
target_link_libraries(launcher PRIVATE phonecore Qt5::Gui Qt5::Network Qt5::Qml Qt5::Quick)

install(TARGETS launcher RUNTIME DESTINATION bin)
