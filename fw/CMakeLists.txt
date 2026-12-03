cmake_minimum_required(VERSION 3.20)
set(CMAKE_TOOLCHAIN_FILE ${CMAKE_CURRENT_SOURCE_DIR}/cmake/arm-none-eabi.cmake)
project(zt_dq02_fw C ASM)

# Override with -DFW_VERSION=x.y.z; not cached so bumping it here always takes effect.
if(NOT DEFINED FW_VERSION)
  set(FW_VERSION "1.2.0")
endif()
# Date shown next to the version: the last commit's, else the build day.
if(NOT DEFINED FW_DATE)
  execute_process(COMMAND git log -1 --format=%cs WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
                  OUTPUT_VARIABLE FW_DATE OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET RESULT_VARIABLE git_rc)
  if(NOT git_rc EQUAL 0 OR FW_DATE STREQUAL "")
    string(TIMESTAMP FW_DATE "%Y-%m-%d")
  endif()
endif()
set(AT32_BSP ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/AT32F403A_407_Firmware_Library
    CACHE PATH "Artery AT32F403A/407 firmware library (tools/fetch_third_party.sh)")
if(NOT EXISTS ${AT32_BSP}/libraries)
  message(FATAL_ERROR "AT32 BSP not found at ${AT32_BSP}; run tools/fetch_third_party.sh")
endif()

set(BSP_DRV ${AT32_BSP}/libraries/drivers)
set(BSP_DEV ${AT32_BSP}/libraries/cmsis/cm4/device_support)
set(BSP_USB ${AT32_BSP}/middlewares)

set(CPU_FLAGS -mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard)

add_executable(zt_dq02_fw
  src/main.c
  src/system.c
  src/board.c
  src/lcd.c
  src/gfx.c
  src/gen/font.c
  src/keys.c
  src/usb_vcp.c
  src/analog.c
  src/meas.c
  src/calstore.c
  src/limits.c
  src/hwmodel.c
  src/dsp.c
  src/ui_tools.c
  src/gen/icons.c
  src/frame.c
  src/range.c
  src/calib.c
  src/cs1237.c
  src/battir.c
  src/nvstore.c
  src/nvflash.c
  src/settings.c
  src/fmt.c
  src/app.c
  src/scpi.c
  src/ui_main.c
  src/ui_menu.c
  src/ui_guides.c
  src/ui_help.c
  src/ui_timer.c
  src/timer.c
  src/ui_game.c
  src/ui_extra.c
  src/ui_decode.c
  src/decode.c
  src/logic.c
  src/ui_logic.c
  src/therm.c
  src/qr.c
  src/gen/images.c
  src/game.c
  src/interrupts.c
  src/syscalls.c
  src/reset.s
  ${BSP_DEV}/startup/gcc/startup_at32f403a_407.s
  ${BSP_DEV}/system_at32f403a_407.c
  ${BSP_DRV}/src/at32f403a_407_crm.c
  ${BSP_DRV}/src/at32f403a_407_gpio.c
  ${BSP_DRV}/src/at32f403a_407_misc.c
  ${BSP_DRV}/src/at32f403a_407_tmr.c
  ${BSP_DRV}/src/at32f403a_407_usart.c
  ${BSP_DRV}/src/at32f403a_407_usb.c
  ${BSP_DRV}/src/at32f403a_407_wdt.c
  ${BSP_DRV}/src/at32f403a_407_flash.c
  ${BSP_DRV}/src/at32f403a_407_adc.c
  ${BSP_DRV}/src/at32f403a_407_dac.c
  ${BSP_DRV}/src/at32f403a_407_dma.c
  ${BSP_USB}/usbd_drivers/src/usbd_core.c
  ${BSP_USB}/usbd_drivers/src/usbd_int.c
  ${BSP_USB}/usbd_drivers/src/usbd_sdr.c
  ${BSP_USB}/usbd_class/cdc/cdc_class.c
  ${BSP_USB}/usbd_class/cdc/cdc_desc.c
)

# The BSP SystemInit hardcodes VTOR = 0x08000000 (bootloader); rename it and wrap it in src/system.c.
set_source_files_properties(${BSP_DEV}/system_at32f403a_407.c PROPERTIES COMPILE_DEFINITIONS "SystemInit=bsp_SystemInit")

target_include_directories(zt_dq02_fw PRIVATE
  src src/usb
  ${BSP_DRV}/inc ${BSP_DEV} ${AT32_BSP}/libraries/cmsis/cm4/core_support
  ${BSP_USB}/usbd_drivers/inc ${BSP_USB}/usbd_class/cdc)

target_compile_definitions(zt_dq02_fw PRIVATE AT32F403AVGT7 USE_STDPERIPH_DRIVER
  FW_VERSION="${FW_VERSION}"
  FW_DATE="${FW_DATE}")
target_compile_options(zt_dq02_fw PRIVATE ${CPU_FLAGS} -Os -g3 -Wall -Wextra -Wno-unused-parameter
  -ffunction-sections -fdata-sections -fno-common
  $<$<COMPILE_LANGUAGE:ASM>:-x assembler-with-cpp>)
# BSP / middleware sources are not ours; keep their warnings quiet.
set_source_files_properties(${BSP_DEV}/system_at32f403a_407.c
  ${BSP_DRV}/src/at32f403a_407_crm.c ${BSP_DRV}/src/at32f403a_407_gpio.c ${BSP_DRV}/src/at32f403a_407_misc.c
  ${BSP_DRV}/src/at32f403a_407_tmr.c ${BSP_DRV}/src/at32f403a_407_usart.c ${BSP_DRV}/src/at32f403a_407_usb.c
  ${BSP_DRV}/src/at32f403a_407_wdt.c ${BSP_DRV}/src/at32f403a_407_flash.c
  ${BSP_DRV}/src/at32f403a_407_adc.c ${BSP_DRV}/src/at32f403a_407_dac.c ${BSP_DRV}/src/at32f403a_407_dma.c
  ${BSP_USB}/usbd_drivers/src/usbd_core.c ${BSP_USB}/usbd_drivers/src/usbd_int.c ${BSP_USB}/usbd_drivers/src/usbd_sdr.c
  ${BSP_USB}/usbd_class/cdc/cdc_class.c ${BSP_USB}/usbd_class/cdc/cdc_desc.c
  PROPERTIES COMPILE_OPTIONS "-w")

target_link_options(zt_dq02_fw PRIVATE ${CPU_FLAGS}
  -T${CMAKE_CURRENT_SOURCE_DIR}/ld/zt_dq02_app.ld -Wl,--gc-sections -Wl,-Map=zt_dq02_fw.map
  -Wl,--print-memory-usage -Wl,--no-warn-rwx-segments --specs=nano.specs --specs=nosys.specs -u _printf_float)
target_link_libraries(zt_dq02_fw PRIVATE m)
set_target_properties(zt_dq02_fw PROPERTIES SUFFIX .elf)

add_custom_command(TARGET zt_dq02_fw POST_BUILD
  COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:zt_dq02_fw> zt_dq02_fw.bin
  COMMAND ${CMAKE_SIZE} $<TARGET_FILE:zt_dq02_fw>
  COMMAND python3 ${CMAKE_CURRENT_SOURCE_DIR}/../tools/check_image.py zt_dq02_fw.bin
  COMMENT "Creating zt_dq02_fw.bin (flash via USB-Boot)")
