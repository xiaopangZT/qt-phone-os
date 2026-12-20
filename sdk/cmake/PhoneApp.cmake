# phone_add_app(<target>
#   ID <反向域名 id> NAME <显示名> VERSION <x.y.z> VERSION_CODE <整数>
#   ICON <png 路径> [DESCRIPTION <文本>] [MIN_SYSTEM_VERSION <整数>])
#
# 把可执行目标 <target> 按约定布局输出到 ${PHONE_APPS_STAGE_DIR}/<id>/：
#   manifest.json  icon.png  bin/<target>
# 默认 stage 目录为 <build>/sim/apps，即 host 仿真根目录下的 apps，构建后启动器会自动发现。
#
# 同时生成构建目标：
#   <target>_package  把 stage 目录打成 ${PHONE_PACKAGES_DIR}/<id>-<versionCode>-<arch>.tpk
#   <target>_upload   打包后上传到服务器
#   phone_package / upload  汇总目标，打包/上传本工程里的全部应用
# 打包上传由 tools/phonepkg.py 完成。服务器地址取 PHONE_SERVER_URL（留空则由 phonepkg 按
# 环境变量 PHONE_SERVER_URL → ~/.config/phone/phonepkg.json → http://127.0.0.1:8000 决定）；
# token 不进 CMake，只从环境变量 PHONE_UPLOAD_TOKEN 或 phonepkg 配置文件读取。

set(PHONE_SDK_CMAKE_DIR ${CMAKE_CURRENT_LIST_DIR} CACHE INTERNAL "Phone SDK cmake helpers")
set(PHONE_APPS_STAGE_DIR "${CMAKE_BINARY_DIR}/sim/apps" CACHE PATH "Where phone_add_app stages app directories")
set(PHONE_PACKAGES_DIR "${CMAKE_BINARY_DIR}/packages" CACHE PATH "Where phone_package writes .tpk files")
set(PHONE_PKG_TOOL "${CMAKE_CURRENT_LIST_DIR}/../../tools/phonepkg.py" CACHE FILEPATH "Path to phonepkg.py")
set(PHONE_SERVER_URL "" CACHE STRING "App server URL for the upload target (empty: let phonepkg decide)")
option(PHONE_UPLOAD_FORCE "Overwrite an existing package with the same versionCode on upload" OFF)
find_package(Python3 3.8 REQUIRED COMPONENTS Interpreter)
set(PHONE_PYTHON "${Python3_EXECUTABLE}" CACHE INTERNAL "Python used by phone_package/upload")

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

  # 打包很快且输出可复现，每次都重新打，免得漏掉 lib/、res/ 里的改动
  set(pkg "${PHONE_PACKAGES_DIR}/${ARG_ID}-${ARG_VERSION_CODE}-${PHONE_APP_ARCH}.tpk")
  add_custom_target(${target}_package
    COMMAND "${PHONE_PYTHON}" "${PHONE_PKG_TOOL}" pack "${stage}" -o "${pkg}"
    BYPRODUCTS "${pkg}"
    COMMENT "Packaging ${ARG_ID}"
    VERBATIM)
  add_dependencies(${target}_package ${target})

  set(upload_args)
  if(PHONE_SERVER_URL)
    list(APPEND upload_args --server "${PHONE_SERVER_URL}")
  endif()
  if(PHONE_UPLOAD_FORCE)
    list(APPEND upload_args --force)
  endif()
  add_custom_target(${target}_upload
    COMMAND "${PHONE_PYTHON}" "${PHONE_PKG_TOOL}" upload "${pkg}" ${upload_args}
    COMMENT "Uploading ${ARG_ID}"
    USES_TERMINAL
    VERBATIM)
  add_dependencies(${target}_upload ${target}_package)

  if(NOT TARGET phone_package)
    add_custom_target(phone_package)
    add_custom_target(upload)
  endif()
  add_dependencies(phone_package ${target}_package)
  add_dependencies(upload ${target}_upload)
endfunction()
