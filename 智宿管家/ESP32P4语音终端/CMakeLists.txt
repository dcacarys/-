# The following lines of boilerplate have to be in your project's
# CMakeLists in this exact order for cmake to work correctly
cmake_minimum_required(VERSION 3.5)

# The configuration is to prevent compilation errors on the Windows system.
set(CMAKE_OBJECT_PATH_MAX 512)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)

set(COMMON_COMPONENT_DIR ../common_components)
if(NOT EXISTS "${CMAKE_CURRENT_LIST_DIR}/${COMMON_COMPONENT_DIR}")
    if(DEFINED ENV{ESP_DEV_KITS_PATH} AND EXISTS "$ENV{ESP_DEV_KITS_PATH}/examples/common_components")
        set(COMMON_COMPONENT_DIR "$ENV{ESP_DEV_KITS_PATH}/examples/common_components")
    elseif(EXISTS "D:/4_ESP32_VScode/esp-dev-kits_7.0/examples/common_components")
        set(COMMON_COMPONENT_DIR "D:/4_ESP32_VScode/esp-dev-kits_7.0/examples/common_components")
    endif()
endif()

set(EXTRA_COMPONENT_DIRS
    ${COMMON_COMPONENT_DIR}
    Application
    )

set(CXX_COMPILE_OPTIONS
    -Wno-deprecated-enum-enum-conversion
    -Wno-write-strings
)

add_compile_options(
    -Wno-format
    -Wno-unused-variable
    -Wno-missing-field-initializers
    -Wno-unused-but-set-variable
    -Wno-cast-function-type
    -Wno-ignored-qualifiers
)

set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wno-deprecated-enum-enum-conversion")

project(esp_brookesia_demo VERSION 1.0.1)
