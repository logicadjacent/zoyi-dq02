/* AT32 BSP configuration for the ZT-DQ02 firmware. */
#ifndef __AT32F403A_407_CONF_H
#define __AT32F403A_407_CONF_H

#ifdef __cplusplus
extern "C" {
#endif

#define HEXT_VALUE               ((uint32_t)8000000)  /* Y1: 8 MHz crystal */
#define HEXT_STARTUP_TIMEOUT     ((uint16_t)0x3000)
#define HICK_VALUE               ((uint32_t)8000000)
#define LEXT_VALUE               ((uint32_t)32768)

#define CRM_MODULE_ENABLED
#define TMR_MODULE_ENABLED
#define GPIO_MODULE_ENABLED
#define USART_MODULE_ENABLED
#define FLASH_MODULE_ENABLED
#define WDT_MODULE_ENABLED
#define USB_MODULE_ENABLED
#define MISC_MODULE_ENABLED
#define ADC_MODULE_ENABLED
#define DAC_MODULE_ENABLED
#define DMA_MODULE_ENABLED

#include "at32f403a_407_crm.h"
#include "at32f403a_407_tmr.h"
#include "at32f403a_407_gpio.h"
#include "at32f403a_407_usart.h"
#include "at32f403a_407_flash.h"
#include "at32f403a_407_wdt.h"
#include "at32f403a_407_usb.h"
#include "at32f403a_407_misc.h"
#include "at32f403a_407_adc.h"
#include "at32f403a_407_dac.h"
#include "at32f403a_407_dma.h"

#ifdef __cplusplus
}
#endif

#endif
