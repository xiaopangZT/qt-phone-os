function(phone_add_test name)
  add_executable(${name} ${name}.cpp)
  target_link_libraries(${name} PRIVATE phonecore Qt5::Test)
  add_test(NAME ${name} COMMAND ${name})
  set_tests_properties(${name} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endfunction()

phone_add_test(tst_phoneconfig)
