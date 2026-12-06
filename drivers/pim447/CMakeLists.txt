# zmk-driver-pim447/CMakeLists.txt
# Top-level build file for the PIM447 trackball driver module.

zephyr_include_directories(include)

if(CONFIG_PIM447)
    zephyr_library()
    zephyr_library_sources(drivers/input/pim447.c)
    if(CONFIG_PIM447_STATUS_LED)
        # ZMK event headers (zmk/event_manager.h etc.)
        zephyr_library_include_directories(${CMAKE_SOURCE_DIR}/include)
        zephyr_library_sources(drivers/input/pim447_status.c)
    endif()
endif()
