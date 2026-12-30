cmake_minimum_required(VERSION 3.20)
project(ztos-w10m-host CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(PkgConfig REQUIRED)
pkg_check_modules(DRM REQUIRED libdrm)
pkg_check_modules(GBM REQUIRED gbm)
pkg_check_modules(EGL REQUIRED egl)
pkg_check_modules(GLES3 REQUIRED glesv2)
pkg_check_modules(LIBINPUT REQUIRED libinput)
pkg_check_modules(UDEV REQUIRED libudev)
pkg_check_modules(PIPEWIRE REQUIRED libpipewire-0.3)
pkg_check_modules(V4L2 REQUIRED libv4l2 libv4lconvert)

add_executable(ztos-w10m-host
  main.cpp
  socket_client.cpp
  drm_display.cpp
  input_bridge.cpp
  audio_bridge.cpp
  camera_bridge.cpp
  phone_bridge.cpp
  storage_bridge.cpp
  ipc_bridge.cpp
)

target_include_directories(ztos-w10m-host PRIVATE
  ${DRM_INCLUDE_DIRS}
  ${GBM_INCLUDE_DIRS}
  ${EGL_INCLUDE_DIRS}
  ${GLES3_INCLUDE_DIRS}
  ${LIBINPUT_INCLUDE_DIRS}
  ${UDEV_INCLUDE_DIRS}
  ${PIPEWIRE_INCLUDE_DIRS}
  ${V4L2_INCLUDE_DIRS}
)

target_compile_options(ztos-w10m-host PRIVATE
  -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers
)

target_link_libraries(ztos-w10m-host PRIVATE
  ${DRM_LIBRARIES}
  ${GBM_LIBRARIES}
  ${EGL_LIBRARIES}
  ${GLES3_LIBRARIES}
  ${LIBINPUT_LIBRARIES}
  ${UDEV_LIBRARIES}
  ${PIPEWIRE_LIBRARIES}
  ${V4L2_LIBRARIES}
  pthread
)
