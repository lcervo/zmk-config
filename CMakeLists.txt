# Zephyr module code for this zmk-config (see zephyr/module.yml).

zephyr_include_directories(include)

add_subdirectory(drivers/pim447)
add_subdirectory(drivers/iqs5xx)

if(CONFIG_ZMK_TRACKBALL_TUNE)
    zephyr_library_named(zmk_trackball_tune)
    # ZMK headers (drivers/behavior.h, drivers/input_processor.h, zmk/...)
    zephyr_library_include_directories(${CMAKE_SOURCE_DIR}/include)
    zephyr_library_sources(src/trackball_tune.c)
endif()

if(CONFIG_ZMK_EXT_POWER_ON_AT_BOOT)
    zephyr_library_named(zmk_ext_power_on_boot)
    zephyr_library_include_directories(${CMAKE_SOURCE_DIR}/include)
    zephyr_library_sources(src/ext_power_on_boot.c)
endif()

if(CONFIG_ZMK_PERSISTENT_LAYERS)
    zephyr_library_named(zmk_persistent_layers)
    zephyr_library_include_directories(${CMAKE_SOURCE_DIR}/include)
    zephyr_library_sources(src/persistent_layers.c)
endif()

if(CONFIG_ZMK_LAYER_ORDER_REPAIR)
    zephyr_library_named(zmk_layer_order_repair)
    zephyr_library_include_directories(${CMAKE_SOURCE_DIR}/include)
    zephyr_library_sources(src/layer_order_repair.c)
endif()

if(CONFIG_ZMK_INPUT_MERGE)
    zephyr_library_named(zmk_input_merge)
    zephyr_library_sources(src/input_merge.c)
endif()
