#include <display_IS31FL3733.h>
#include "esp_log.h"
#ifndef _swap_int16_t
#define _swap_int16_t(a, b) \
  {                         \
    int16_t t = a;          \
    a = b;                  \
    b = t;                  \
  }
#endif

static uint8_t _lut[64][2] =
    {
        {0, 0},
        {1, 0},
        {2, 0},
        {3, 0},
        {4, 0},
        {5, 0},
        {6, 0},
        {7, 0},
        {8, 0},
        {9, 0},
        {10, 0},
        {11, 0},
        {12, 0},
        {13, 0},
        {14, 0},
        {15, 0},
        {0, 3},
        {1, 3},
        {2, 3},
        {3, 3},
        {4, 3},
        {5, 3},
        {6, 3},
        {7, 3},
        {8, 3},
        {9, 3},
        {10, 3},
        {11, 3},
        {12, 3},
        {13, 3},
        {14, 3},
        {15, 3},
        {0, 6},
        {1, 6},
        {2, 6},
        {3, 6},
        {4, 6},
        {5, 6},
        {6, 6},
        {7, 6},
        {8, 6},
        {9, 6},
        {10, 6},
        {11, 6},
        {12, 6},
        {13, 6},
        {14, 6},
        {15, 6},
        {0, 9},
        {1, 9},
        {2, 9},
        {3, 9},
        {4, 9},
        {5, 9},
        {6, 9},
        {7, 9},
        {8, 9},  // 56
        {9, 9},  // 57
        {10, 9}, // 58
        {11, 9}, // 59
        {12, 9}, // 60
        {13, 9}, // 61
        {14, 9}, // 62
        {15, 9}, // 63
};

// reference - https://github.com/newdigate/rgb565_colors
uint16_t colour_pack[16] = {
    0x7840, // Barn red
    0xE004, // Cadmium red
    0xD9E5, // Chilli red
    0x8DA0, // Apple green
    0x67E0, // Bright green
    0x0653, // Carribean green
    0x018C, // Berkeley Blue
    0x5D7D, // Blue jeans
    0x897B, // Blue violet
    0x901A, // Dark violet
    0x981F, // Vivid violet
    0xB81F, // Electric purple
    0xDB9F, // Heliotrope
    0xC9CF, // Fuchsia purple
    0xFCCC, // Atomic Tangerine
    0xEC25, // Cadmium Orange
};

uint8_t
Display_IS31FL3733::IS31FL3733_ReadCommonReg(uint8_t reg_addr)
{
  uint8_t val = 0xFF;
  _i2c_dev->write_then_read(&reg_addr, 1, &val, 1);

  return val;
}

void Display_IS31FL3733::IS31FL3733_WriteCommonReg(uint8_t reg_addr, uint8_t reg_value)
{
  // Write value to register.
  uint8_t cmd[2] = {reg_addr, reg_value};
  _i2c_dev->write(cmd, 2);
}

void Display_IS31FL3733::IS31FL3733_SelectPage(uint8_t page)
{
  // Unlock Command Register.
  IS31FL3733_WriteCommonReg(IS31FL3733_PSWL, IS31FL3733_PSWL_ENABLE);
  // Select requested page in Command Register.
  IS31FL3733_WriteCommonReg(IS31FL3733_PSR, page);
}

uint8_t Display_IS31FL3733::IS31FL3733_ReadPagedReg(uint16_t reg_addr)
{
  uint8_t reg_value = 0xFF;

  // Select register page.
  IS31FL3733_SelectPage(IS31FL3733_GET_PAGE(reg_addr));
  // Read value from register.
  uint8_t wr_buff = IS31FL3733_GET_ADDR(reg_addr);
  _i2c_dev->write_then_read(&wr_buff, 1, &reg_value, 1);

  // Return register value.
  return reg_value;
}

void Display_IS31FL3733::IS31FL3733_WritePagedReg(uint16_t reg_addr, uint8_t reg_value)
{
  // Select register page.
  IS31FL3733_SelectPage(IS31FL3733_GET_PAGE(reg_addr));
  // Write value to register.
  uint8_t cmd[2] = {IS31FL3733_GET_ADDR(reg_addr), reg_value};
  _i2c_dev->write(cmd, 2);
}

void Display_IS31FL3733::IS31FL3733_WritePagedRegs(uint16_t reg_addr, uint8_t *values, uint8_t count)
{
  // Select registers page.
  IS31FL3733_SelectPage(IS31FL3733_GET_PAGE(reg_addr));
  // Write values to registers.
  uint8_t cmd[count + 1] = {0x00};
  cmd[0] = IS31FL3733_GET_ADDR(reg_addr);
  memcpy(&cmd[1], values, count);
  _i2c_dev->write(cmd, count + 1);
}

void Display_IS31FL3733::IS31FL3733_SetGCC(uint8_t gcc)
{
  // Write gcc value to Global Current Control (GCC) register.
  IS31FL3733_WritePagedReg(IS31FL3733_GCC, gcc);
}

void Display_IS31FL3733::IS31FL3733_SetSWPUR(IS31FL3733_RESISTOR resistor)
{
  // Write resistor value to SWPUR register.
  IS31FL3733_WritePagedReg(IS31FL3733_SWPUR, resistor);
}

void Display_IS31FL3733::IS31FL3733_SetCSPDR(IS31FL3733_RESISTOR resistor)
{
  // Write resistor value to CSPDR register.
  IS31FL3733_WritePagedReg(IS31FL3733_CSPDR, resistor);
}

void Display_IS31FL3733::IS31FL3733_SetLEDState(uint8_t cs, uint8_t sw, IS31FL3733_LED_STATE state)
{
  uint8_t offset;

  // Check SW boundaries.
  if (sw < IS31FL3733_SW)
  {
    // Check CS boundaries.
    if (cs < IS31FL3733_CS)
    {
      // Set state of individual LED.
      // Calculate LED bit offset.
      offset = (sw << 1) + (cs / 8);
      // Update state of LED in internal buffer.
      if (state == IS31FL3733_LED_STATE_OFF)
      {
        // Clear bit for selected LED.
        _leds[offset] &= ~(0x01 << (cs % 8));
      }
      else
      {
        // Set bit for selected LED.
        _leds[offset] |= 0x01 << (cs % 8);
      }
      // Write updated LED state to device register.
      IS31FL3733_WritePagedReg(IS31FL3733_LEDONOFF + offset, _leds[offset]);
    }
    else
    {
      // Set state of full row selected by SW.
      // Calculate row offset.
      offset = sw << 1;
      // Update state of row LEDs in internal buffer.
      if (state == IS31FL3733_LED_STATE_OFF)
      {
        // Clear 16 bits for selected row LEDs.
        _leds[offset] = 0x00;
        _leds[offset + 1] = 0x00;
      }
      else
      {
        // Set 16 bits for selected row LEDs.
        _leds[offset] = 0xFF;
        _leds[offset + 1] = 0xFF;
      }
      // Write updated LEDs state to device registers.
      IS31FL3733_WritePagedRegs(IS31FL3733_LEDONOFF + offset, &_leds[offset], IS31FL3733_CS / 8);
    }
  }
  else
  {
    // Check CS boundaries.
    if (cs < IS31FL3733_CS)
    {
      // Set state of full column selected by CS.
      for (sw = 0; sw < IS31FL3733_SW; sw++)
      {
        // Calculate LED bit offset.
        offset = (sw << 1) + (cs / 8);
        // Update state of LED in internal buffer.
        if (state == IS31FL3733_LED_STATE_OFF)
        {
          // Clear bit for selected LED.
          _leds[offset] &= ~(0x01 << (cs % 8));
        }
        else
        {
          // Set bit for selected LED.
          _leds[offset] |= 0x01 << (cs % 8);
        }
        // Write updated LED state to device register.
        IS31FL3733_WritePagedReg(IS31FL3733_LEDONOFF + offset, _leds[offset]);
      }
    }
    else
    {
      // Set state of all LEDs.
      for (sw = 0; sw < IS31FL3733_SW; sw++)
      {
        // Update state of all LEDs in internal buffer.
        if (state == IS31FL3733_LED_STATE_OFF)
        {
          // Clear all bits.
          _leds[(sw << 1)] = 0x00;
          _leds[(sw << 1) + 1] = 0x00;
        }
        else
        {
          // Set all bits.
          _leds[(sw << 1)] = 0xFF;
          _leds[(sw << 1) + 1] = 0xFF;
        }
      }
      // Write updated LEDs state to device registers.
      IS31FL3733_WritePagedRegs(IS31FL3733_LEDONOFF, _leds, IS31FL3733_SW * IS31FL3733_CS / 8);
    }
  }
}

void Display_IS31FL3733::IS31FL3733_SetLEDPWM(uint8_t cs, uint8_t sw, uint8_t value)
{
  uint8_t offset;

  // Check SW boundaries.
  if (sw < IS31FL3733_SW)
  {
    // Check CS boundaries.
    if (cs < IS31FL3733_CS)
    {
      // Set PWM of individual LED.
      // Calculate LED offset.
      offset = sw * IS31FL3733_CS + cs;
      // Write LED PWM value to device register.
      IS31FL3733_WritePagedReg(IS31FL3733_LEDPWM + offset, value);
    }
    else
    {
      // Set PWM of full row selected by SW.
      for (cs = 0; cs < IS31FL3733_CS; cs++)
      {
        // Calculate LED offset.
        offset = sw * IS31FL3733_CS + cs;
        // Write LED PWM value to device register.
        IS31FL3733_WritePagedReg(IS31FL3733_LEDPWM + offset, value);
      }
    }
  }
  else
  {
    // Check CS boundaries.
    if (cs < IS31FL3733_CS)
    {
      // Set PWM of full column selected by CS.
      for (sw = 0; sw < IS31FL3733_SW; sw++)
      {
        // Calculate LED offset.
        offset = sw * IS31FL3733_CS + cs;
        // Write LED PWM value to device register.
        IS31FL3733_WritePagedReg(IS31FL3733_LEDPWM + offset, value);
      }
    }
    else
    {
      // Set PWM of all LEDs.
      for (sw = 0; sw < IS31FL3733_SW; sw++)
      {
        for (cs = 0; cs < IS31FL3733_CS; cs++)
        {
          // Calculate LED offset.
          offset = sw * IS31FL3733_CS + cs;
          // Write LED PWM value to device register.
          IS31FL3733_WritePagedReg(IS31FL3733_LEDPWM + offset, value);
        }
      }
    }
  }
}

void Display_IS31FL3733::IS31FL3733_SetLEDMode(uint8_t cs, uint8_t sw, IS31FL3733_LED_MODE mode)
{
  uint8_t offset;

  // Check SW boundaries.
  if (sw < IS31FL3733_SW)
  {
    // Check CS boundaries.
    if (cs < IS31FL3733_CS)
    {
      // Set mode of individual LED.
      // Calculate LED offset.
      offset = sw * IS31FL3733_CS + cs;
      // Write LED mode to device register.
      IS31FL3733_WritePagedReg(IS31FL3733_LEDABM + offset, mode);
    }
    else
    {
      // Set mode of full row selected by SW.
      for (cs = 0; cs < IS31FL3733_CS; cs++)
      {
        // Calculate LED offset.
        offset = sw * IS31FL3733_CS + cs;
        // Write LED mode to device register.
        IS31FL3733_WritePagedReg(IS31FL3733_LEDABM + offset, mode);
      }
    }
  }
  else
  {
    // Check CS boundaries.
    if (cs < IS31FL3733_CS)
    {
      // Set mode of full column selected by CS.
      for (sw = 0; sw < IS31FL3733_SW; sw++)
      {
        // Calculate LED offset.
        offset = sw * IS31FL3733_CS + cs;
        // Write LED mode to device register.
        IS31FL3733_WritePagedReg(IS31FL3733_LEDABM + offset, mode);
      }
    }
    else
    {
      // Set mode of all LEDs.
      for (sw = 0; sw < IS31FL3733_SW; sw++)
      {
        for (cs = 0; cs < IS31FL3733_CS; cs++)
        {
          // Calculate LED offset.
          offset = sw * IS31FL3733_CS + cs;
          // Write LED mode to device register.
          IS31FL3733_WritePagedReg(IS31FL3733_LEDABM + offset, mode);
        }
      }
    }
  }
}

void Display_IS31FL3733::IS31FL3733_ConfigABM(IS31FL3733_ABM_NUM n, IS31FL3733_ABM *config)
{
  // Set fade in and fade out time.
  IS31FL3733_WritePagedReg(n, config->T1 | config->T2);
  // Set hold and off time.
  IS31FL3733_WritePagedReg(n + 1, config->T3 | config->T4);
  // Set loop begin/end time and high part of loop times.
  IS31FL3733_WritePagedReg(n + 2, config->Tend | config->Tbegin | ((config->Times >> 8) & 0x0F));
  // Set low part of loop times.
  IS31FL3733_WritePagedReg(n + 3, config->Times & 0xFF);
}

void Display_IS31FL3733::IS31FL3733_StartABM(void)
{
  // Clear B_EN bit in configuration register.
  IS31FL3733_WritePagedReg(IS31FL3733_CR, IS31FL3733_CR_SSD);
  // Set B_EN bit in configuration register.
  IS31FL3733_WritePagedReg(IS31FL3733_CR, IS31FL3733_CR_BEN | IS31FL3733_CR_SSD);
  // Write 0x00 to Time Update Register to update ABM settings.
  IS31FL3733_WritePagedReg(IS31FL3733_TUR, 0x00);
}

Display_IS31FL3733::Display_IS31FL3733(uint8_t width, uint8_t height)
    : Display_GFX(8, 8) {}

void Display_IS31FL3733::setMaster(bool state)
{
  is_master = state;
}
/**************************************************************************/
/*!
    @brief Initialize hardware and clear display
    @param addr The I2C address we expect to find the chip at
    @param theWire The TwoWire I2C bus device to use, defaults to &Wire
    @returns True on success, false if chip isnt found
*/
/**************************************************************************/
bool Display_IS31FL3733::begin(uint8_t addr, TwoWire *theWire)
{
  _i2c_dev = new Display_I2CDevice(addr, theWire);

  _i2c_dev->setSpeed(1000000);

  // Read reset register to reset device.
  IS31FL3733_ReadPagedReg(IS31FL3733_RESET);
  // Clear software reset in configuration register.
  if (is_master)
  {
    IS31FL3733_WritePagedReg(IS31FL3733_CR, IS31FL3733_CR_SYNC_MASTER | IS31FL3733_CR_SSD);
  }
  else
  {
    IS31FL3733_WritePagedReg(IS31FL3733_CR, IS31FL3733_CR_SYNC_SLAVE | IS31FL3733_CR_SSD);
  }
  // Clear state of all LEDs in internal buffer and sync buffer to device.
  IS31FL3733_SetLEDState(IS31FL3733_CS, IS31FL3733_SW, IS31FL3733_LED_STATE_OFF);
  // Setup GCC for the module
  IS31FL3733_SetGCC(0xF0);

  IS31FL3733_SetSWPUR(IS31FL3733_RESISTOR_32K);

  memset(_leds, 0x00, sizeof(_leds));

  memset(_pwm_frame, 0, sizeof(_pwm_frame));
  _frame_mutex = xSemaphoreCreateMutex();

  if (_frame_mutex == NULL)
  {
    ESP_LOGE("display", "Failed to create mutex for frame buffer");
    return false;
  }

  return true;
}

/**************************************************************************/
/*!
    @brief Sets all LEDs on & 0 PWM for current frame.
*/
/**************************************************************************/
void Display_IS31FL3733::clear(void)
{
  if (xSemaphoreTake(_frame_mutex, portMAX_DELAY))
  {
    memset(_pwm_frame, 0x00, sizeof(_pwm_frame));
    xSemaphoreGive(_frame_mutex);
  }
  display();
}

void Display_IS31FL3733::display()
{
  if (xSemaphoreTake(_frame_mutex, portMAX_DELAY))
  {
    for (uint8_t sw = 0; sw < IS31FL3733_SW; sw++)
    {
      for (uint8_t cs = 0; cs < IS31FL3733_CS; cs++)
      {
        uint8_t offset = sw * IS31FL3733_CS + cs;
        uint8_t value = _pwm_frame[offset];
        IS31FL3733_SetLEDPWM(cs, sw, value);
      }
      vTaskDelay(1);
    }
    xSemaphoreGive(_frame_mutex);
  }
}

/**************************************************************************/
/*!
    @brief Display GFX low level accesssor - sets a 8-bit PWM pixel value
    handles rotation and pixel arrangement, unlike setLEDPWM
    @param x The x position, starting with 0 for left-most side
    @param y The y position, starting with 0 for top-most side
    @param color a 16-bit value, takes 0 (black) to 65535(white)
*/
/**************************************************************************/
void Display_IS31FL3733::drawPixel(int16_t x, int16_t y, uint16_t color)
{
  if (x < 0 || y < 0 || x > 7 || y > 7)
    return;

  uint8_t r = ((color & 0xF800) >> 8);
  uint8_t g = ((color & 0x07E0) >> 3);
  uint8_t b = ((color & 0x001F) << 3);

  switch (getRotation())
  {
  case 1:
    _swap_int16_t(x, y);
    x = 8 - x - 1;
    break;
  case 2:
    x = 8 - x - 1;
    y = 8 - y - 1;
    break;
  case 3:
    _swap_int16_t(x, y);
    y = 8 - y - 1;
    break;
  }

  uint8_t point = (x * 8) + y;
  uint8_t base_x = _lut[point][0];
  uint8_t base_y = _lut[point][1];
  base_x = base_x >= 8 ? (15 - base_x) + 8 : 7 - base_x;

  if (xSemaphoreTake(_frame_mutex, portMAX_DELAY))
  {
    _pwm_frame[(base_y + 0) * 16 + base_x] = r;
    _pwm_frame[(base_y + 1) * 16 + base_x] = g;
    _pwm_frame[(base_y + 2) * 16 + base_x] = b;
    xSemaphoreGive(_frame_mutex);
  }
  return;
}
