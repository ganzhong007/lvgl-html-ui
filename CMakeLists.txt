cmake_minimum_required(VERSION 3.16)
project(html_ui C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)

# ---- Paths (override on command line) -----------------------------------
if(NOT DEFINED LVGL_DIR)
    set(LVGL_DIR ${CMAKE_SOURCE_DIR}/../lvgl)
endif()
if(NOT DEFINED LITEHTML_DIR)
    set(LITEHTML_DIR ${CMAKE_SOURCE_DIR}/../litehtml)
endif()
if(NOT DEFINED MQJS_DIR)
    set(MQJS_DIR ${CMAKE_SOURCE_DIR}/../mquickjs)
endif()

# Prebuilt static libraries produced by the cross-compile steps
if(NOT DEFINED LITEHTML_LIB)
    set(LITEHTML_LIB ${LITEHTML_DIR}/build-armhf/liblitehtml.a)
endif()
if(NOT DEFINED MQJS_LIB)
    set(MQJS_LIB ${MQJS_DIR}/libmquickjs.a)
endif()

# ---- LVGL config ---------------------------------------------------------
# Point LVGL's build at our lv_conf.h
set(LV_CONF_PATH ${CMAKE_SOURCE_DIR}/lv_conf.h CACHE PATH "lv_conf.h location")

add_subdirectory(${LVGL_DIR} ${CMAKE_BINARY_DIR}/lvgl)

# ---- Our executable ------------------------------------------------------
add_executable(html_ui
    src/main.cpp
    src/lv_html.cpp
    src/lvgl_html_container.cpp
)

target_include_directories(html_ui PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${LVGL_DIR}
    ${LITEHTML_DIR}/include
    ${MQJS_DIR}
    # LVGL generates Wayland xdg-shell protocol headers into its build dir
    # and only adds them privately to the lvgl target; consumers of lvgl.h
    # need them too.
    ${CMAKE_BINARY_DIR}/lvgl/wayland-protocols
)

# litehtml precompiled static lib (contains gumbo)
add_library(litehtml_lib STATIC IMPORTED)
set_target_properties(litehtml_lib PROPERTIES
    IMPORTED_LOCATION ${LITEHTML_LIB})

# gumbo parser is built as a separate static lib by litehtml's CMake
if(NOT DEFINED GUMBO_LIB)
    set(GUMBO_LIB ${LITEHTML_DIR}/build-armhf/src/gumbo/libgumbo.a)
endif()
add_library(gumbo_lib STATIC IMPORTED)
set_target_properties(gumbo_lib PROPERTIES
    IMPORTED_LOCATION ${GUMBO_LIB})

# MQuickJS precompiled static lib
add_library(mquickjs_lib STATIC IMPORTED)
set_target_properties(mquickjs_lib PROPERTIES
    IMPORTED_LOCATION ${MQJS_LIB})

target_link_libraries(html_ui
    lvgl
    litehtml_lib
    gumbo_lib
    mquickjs_lib
)

# ---- Display / GL libraries --------------------------------------------
# Target runs a Wayland compositor (wayland-egl), so LVGL uses the Wayland
# EGL display driver. These libs come from the OS on the OrangePi PC:
#   libwayland-client, libwayland-egl, libxkbcommon, libEGL (Mesa/lima),
#   libGLESv2, libgbm, libdrm
# For cross builds the armhf libs live in the multiarch paths
# (/usr/lib/arm-linux-gnueabihf) and are found automatically by the
# cross-linker, so we just name them. For a native build the same names work.
target_link_libraries(html_ui
    wayland-client
    wayland-egl
    xkbcommon
    EGL
    GLESv2
    gbm
    drm
    pthread
    dl
    rt
    m
)

# ---- Assets (sample.html, app.js) --------------------------------------
# main.cpp opens "sample.html" and "app.js" with relative paths at runtime,
# so copy them next to the built binary. Re-run on every build so edits
# in assets/ are picked up without a manual refresh.
add_custom_command(
    TARGET html_ui POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_SOURCE_DIR}/assets/sample.html
        ${CMAKE_SOURCE_DIR}/assets/app.js
        $<TARGET_FILE_DIR:html_ui>
    COMMENT "Copying assets/ → build dir"
)
