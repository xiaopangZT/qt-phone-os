# phone_add_app(<target>
#   ID <反向域名 id> NAME <显示名> VERSION <x.y.z> VERSION_CODE <整数>
#   ICON <png 路径> [DESCRIPTION <文本>] [MIN_SYSTEM_VERSION <整数>])
#
# 把可执行目标 <target> 按约定布局输出到 ${PHONE_APPS_STAGE_DIR}/<id>/：
#   manifest.json  icon.png  bin/<target>
# 默认 stage 目录为 <build>/sim/apps，即 host 仿真根目录下的 apps，构建后启动器会自动发现。

set(PHONE_SDK_CMAKE_DIR ${CMAKE_CURRENT_LIST_DIR} CACHE INTERNAL "Phone SDK cmake helpers")
set(PHONE_APPS_STAGE_DIR "${CMAKE_BINARY_DIR}/sim/apps" CACHE PATH "Where phone_add_app stages app directories")

function(phone_add_app target)
  cmake_parse_arguments(ARG "" "ID;NAME;VERSION;VERSION_CODE;ICON;DESCRIPTION;MIN_SYSTEM_VERSION" "" ${ARGN})
  foreach(req ID NAME VERSION VERSION_CODE ICON)
    if(NOT ARG_${req})
      message(FATAL_ERROR "phone_add_app(${target}): ${req} is required")
    endif()
  endforeach()
  if(NOT ARG_ID MATCHES "^[a-z0-9_]+(\\.[a-z0-9_]+)+$")
    message(FATAL_ERROR "phone_add_app(${target}): invalid ID '${ARG_ID}'")
  endif()
  if(NOT ARG_VERSION_CODE MATCHES "^[1-9][0-9]*$")
    message(FATAL_ERROR "phone_add_app(${target}): VERSION_CODE must be a positive integer")
  endif()
  if(NOT DEFINED ARG_MIN_SYSTEM_VERSION)
    set(ARG_MIN_SYSTEM_VERSION 1)
  endif()
  foreach(text NAME VERSION DESCRIPTION)
    if(ARG_${text} MATCHES "[\"\\\\]")
      message(FATAL_ERROR "phone_add_app(${target}): ${text} must not contain quotes or backslashes")
    endif()
  endforeach()

  string(TOLOWER "${CMAKE_SYSTEM_PROCESSOR}" proc)
  if(proc MATCHES "^(x86_64|amd64)$")
    set(PHONE_APP_ARCH x86_64)
  elseif(proc MATCHES "^(aarch64|arm64)$")
    set(PHONE_APP_ARCH aarch64)
  else()
    message(FATAL_ERROR "phone_add_app: unsupported CMAKE_SYSTEM_PROCESSOR '${CMAKE_SYSTEM_PROCESSOR}'")
  endif()

  set(stage "${PHONE_APPS_STAGE_DIR}/${ARG_ID}")
  set(PHONE_APP_EXEC "bin/${target}")

  set_target_properties(${target} PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${stage}/bin"
    PHONE_APP_ID "${ARG_ID}"
    PHONE_APP_STAGE_DIR "${stage}")
  target_link_libraries(${target} PRIVATE phonesdk)

  configure_file("${PHONE_SDK_CMAKE_DIR}/manifest.json.in" "${stage}/manifest.json" @ONLY)
  configure_file("${ARG_ICON}" "${stage}/icon.png" COPYONLY)
endfunction()
