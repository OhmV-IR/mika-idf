#pragma once
#include "sdkconfig.h"
#include "TCA9554PWR.h"
#include "Touch_CST816.h"

#define LCD_Backlight_PIN   5
// The backlight's PWM: the highest frequency that 12 bits allow, 80 MHz / 4096. 12 bits, because the lowest brightness is
// on for only 0.6% of the time. A lower frequency would allow more, but people can hear those, and it could reach the speaker
#define Frequency       19531   // Hz
#define Resolution      12      // Bits
#define Backlight_MAX   (1 << Resolution)

#define EXAMPLE_LCD_WIDTH                   (360)
#define EXAMPLE_LCD_HEIGHT                  (360)
#define EXAMPLE_LCD_COLOR_BITS              (16)

#define ESP_PANEL_HOST_SPI_ID_DEFAULT       (SPI2_HOST)
#define ESP_PANEL_LCD_SPI_MODE              (0)                   // 0/1/2/3, typically set to 0
#define ESP_PANEL_LCD_SPI_CLK_HZ            (80 * 1000 * 1000)    // Should be an integer divisor of 80M, typically set to 40M
#define ESP_PANEL_LCD_SPI_TRANS_QUEUE_SZ    (10)                  // Typically set to 10
#define ESP_PANEL_LCD_SPI_CMD_BITS          (32)                  // Typically set to 32
#define ESP_PANEL_LCD_SPI_PARAM_BITS        (8)                   // Typically set to 8

#define ESP_PANEL_LCD_SPI_IO_TE             (18)
#define ESP_PANEL_LCD_SPI_IO_SCK            (40)
#define ESP_PANEL_LCD_SPI_IO_DATA0          (46)
#define ESP_PANEL_LCD_SPI_IO_DATA1          (45)
#define ESP_PANEL_LCD_SPI_IO_DATA2          (42)
#define ESP_PANEL_LCD_SPI_IO_DATA3          (41)
#define ESP_PANEL_LCD_SPI_IO_CS             (21)
#define EXAMPLE_LCD_PIN_NUM_RST             (-1)    // EXIO2
#define EXAMPLE_LCD_PIN_NUM_BK_LIGHT        (-1)

#define EXAMPLE_LCD_BK_LIGHT_ON_LEVEL       (1)
#define EXAMPLE_LCD_BK_LIGHT_OFF_LEVEL !EXAMPLE_LCD_BK_LIGHT_ON_LEVEL

// A tenth of the screen, which is what LVGL draws at a time. Sending it in one go saves interrupts and pauses
#define ESP_PANEL_HOST_SPI_MAX_TRANSFER_SIZE   (EXAMPLE_LCD_WIDTH * EXAMPLE_LCD_HEIGHT / 10 * EXAMPLE_LCD_COLOR_BITS / 8)

void ST77916_Init();

bool LCD_Init();  // False if the panel could not be set up
void LCD_addWindow(uint16_t Xstart, uint16_t Ystart, uint16_t Xend, uint16_t Yend,uint16_t* color);

#if CONFIG_UI_SCREENSHOT
// What LCD_addWindow has spent time on since startup, in microseconds. For measuring slides, see Screenshot.cpp
typedef struct {
  uint32_t swapping;  // Swapping the two bytes of each pixel
  uint32_t waiting;   // Waiting until the display has taken the pixels before these, and handing over the new ones
  uint32_t sending;   // Pixels being on their way to the display, which goes on while the processor does other work
} LCD_Times;

LCD_Times LCD_Get_Times(void);
#endif

// backlight
bool Backlight_Init();                 // It stays off until Set_Backlight. If it returns false, it is fully on instead
void Set_Backlight(uint32_t duty);     // How long it is on, from 0 to Backlight_MAX. DisplayService.cpp decides
