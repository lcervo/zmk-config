# Azoteq IQS5xx trackpad driver (vendored, see VENDORED.md).

if(CONFIG_INPUT_AZOTEQ_IQS5XX)
    zephyr_library_named(zmk_iqs5xx)
    zephyr_library_sources(drivers/input/iqs5xx.c)
endif()
