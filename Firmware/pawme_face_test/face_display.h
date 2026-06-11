#pragma once

#include <Wire.h>
#include "IS31FL3733.h"

using namespace IS31FL3733;

// ============================================================
//  Pixel-to-hardware LUT (from Zippy Display V1 board layout)
//  Maps each of 64 pixels (8x8 per IC) to {cs, sw_base}
//  RGB channels at: sw_base+0=R, sw_base+1=G, sw_base+2=B
//  Verified from spashta-speaks display_IS31FL3733.cpp
// ============================================================
static const uint8_t PIXEL_LUT[64][2] = {
  { 0, 0}, { 1, 0}, { 2, 0}, { 3, 0}, { 4, 0}, { 5, 0}, { 6, 0}, { 7, 0},
  { 8, 0}, { 9, 0}, {10, 0}, {11, 0}, {12, 0}, {13, 0}, {14, 0}, {15, 0},
  { 0, 3}, { 1, 3}, { 2, 3}, { 3, 3}, { 4, 3}, { 5, 3}, { 6, 3}, { 7, 3},
  { 8, 3}, { 9, 3}, {10, 3}, {11, 3}, {12, 3}, {13, 3}, {14, 3}, {15, 3},
  { 0, 6}, { 1, 6}, { 2, 6}, { 3, 6}, { 4, 6}, { 5, 6}, { 6, 6}, { 7, 6},
  { 8, 6}, { 9, 6}, {10, 6}, {11, 6}, {12, 6}, {13, 6}, {14, 6}, {15, 6},
  { 0, 9}, { 1, 9}, { 2, 9}, { 3, 9}, { 4, 9}, { 5, 9}, { 6, 9}, { 7, 9},
  { 8, 9}, { 9, 9}, {10, 9}, {11, 9}, {12, 9}, {13, 9}, {14, 9}, {15, 9},
};

// ============================================================
//  I2C callbacks for IS31FL3733 driver
// ============================================================
static uint8_t face_i2c_read(const uint8_t i2c_addr, const uint8_t reg_addr,
                              uint8_t *buffer, const uint8_t length) {
  Wire.beginTransmission(i2c_addr);
  Wire.write(reg_addr);
  Wire.endTransmission();
  byte n = Wire.requestFrom(i2c_addr, length);
  for (int i = 0; i < n && i < length; i++) {
    buffer[i] = Wire.read();
  }
  return n;
}

static uint8_t face_i2c_write(const uint8_t i2c_addr, const uint8_t reg_addr,
                               const uint8_t *buffer, const uint8_t count) {
  Wire.beginTransmission(i2c_addr);
  Wire.write(reg_addr);
  Wire.write(buffer, count);
  return Wire.endTransmission();
}

// ============================================================
//  FaceDisplay — 16x8 RGB LED matrix via two IS31FL3733 ICs
// ============================================================
class FaceDisplay {
public:
  // IC1 = left half (0x50), IC2 = right half (0x5F)
  IS31FL3733Driver ic1;
  IS31FL3733Driver ic2;

  FaceDisplay()
    : ic1(ADDR::GND, ADDR::GND, &face_i2c_read, &face_i2c_write),
      ic2(ADDR::VCC, ADDR::VCC, &face_i2c_read, &face_i2c_write) {}

  // Initialize both ICs
  void init(uint8_t brightness = 128) {
    _initIC(ic1);
    delay(10);
    _initIC(ic2);
    delay(10);
    setBrightness(brightness);
    clear();
    show();
  }

  // Set global brightness (GCC register) on both ICs
  void setBrightness(uint8_t val) {
    ic1.SetGCC(val);
    ic2.SetGCC(val);
  }

  // Clear both framebuffers to black
  void clear() {
    memset(_buf1, 0, sizeof(_buf1));
    memset(_buf2, 0, sizeof(_buf2));
  }

  // Set a single pixel in the 16x8 canvas
  //   x: 0..15 (0..7 = left/IC1, 8..15 = right/IC2)
  //   y: 0..7
  //   r, g, b: 0..255
  void setPixel(uint8_t x, uint8_t y, uint8_t r, uint8_t g, uint8_t b) {
    if (x >= 16 || y >= 8) return;

    uint8_t localX = x;
    uint8_t *buf = _buf1;

    if (x >= 8) {
      localX = x - 8;
      buf = _buf2;
    }

    // Compute LUT index: point = localX * 8 + y
    uint8_t point = localX * 8 + y;
    uint8_t cs = PIXEL_LUT[point][0];
    uint8_t sw_base = PIXEL_LUT[point][1];

    // Apply CS mirroring (from display board PCB layout)
    cs = cs >= 8 ? (15 - cs) + 8 : 7 - cs;

    // Write R, G, B into framebuffer at correct positions
    buf[(sw_base + 0) * 16 + cs] = r;  // Red
    buf[(sw_base + 1) * 16 + cs] = g;  // Green
    buf[(sw_base + 2) * 16 + cs] = b;  // Blue
  }

  // Push framebuffers to hardware
  void show() {
    ic1.SetPWM(_buf1);
    ic2.SetPWM(_buf2);
  }

  // Draw an 8x8 1-bit bitmap at x_offset (0 or 8) with given color
  //   bitmap: 8 bytes, each byte = one row, MSB = leftmost pixel
  //   Physical display: x = top-to-bottom, y = left-to-right
  //   So bitmap row → x (vertical), bitmap col → y (horizontal)
  void drawBitmap(uint8_t x_off, const uint8_t *bitmap, uint8_t r, uint8_t g, uint8_t b) {
    for (uint8_t row = 0; row < 8; row++) {
      uint8_t rowBits = pgm_read_byte(&bitmap[row]);
      for (uint8_t col = 0; col < 8; col++) {
        if (rowBits & (0x80 >> col)) {
          setPixel(x_off + row, col, r, g, b);
        }
      }
    }
  }

  // Draw a full expression (left + right eye bitmaps with colors)
  void drawExpression(const uint8_t *leftEye, const uint8_t *rightEye,
                      uint8_t r, uint8_t g, uint8_t b) {
    clear();
    drawBitmap(0, leftEye, r, g, b);   // Left eye on IC1
    drawBitmap(8, rightEye, r, g, b);  // Right eye on IC2
    show();
  }

  // Pixel test mode: lights up one pixel at a time across the 16x8 grid
  void runPixelTest() {
    Serial.println("\n=== PIXEL MAPPING TEST ===");
    Serial.println("  One pixel at a time. Verify position matches printed (x,y).");
    Serial.println("  Press any key to skip to next pixel.\n");

    for (uint8_t x = 0; x < 16; x++) {
      for (uint8_t y = 0; y < 8; y++) {
        clear();
        setPixel(x, y, 255, 255, 255);  // White pixel
        show();
        Serial.printf("  Pixel (%d, %d) — %s eye, col %d, row %d\n",
                       x, y, x < 8 ? "LEFT" : "RIGHT", x % 8, y);

        // Wait 500ms or until serial input
        unsigned long start = millis();
        while (millis() - start < 500) {
          if (Serial.available()) {
            Serial.read();  // consume
            break;
          }
          delay(10);
        }
      }
    }

    clear();
    show();
    Serial.println("\n  Pixel test complete.\n");
  }

private:
  uint8_t _buf1[192];  // PWM framebuffer for IC1 (left half)
  uint8_t _buf2[192];  // PWM framebuffer for IC2 (right half)

  void _initIC(IS31FL3733Driver &ic) {
    ic.Init();
    delay(5);
    ic.SetSWPUR(RESISTOR::RESISTOR_32K);
    ic.SetCSPDR(RESISTOR::RESISTOR_32K);
    delay(5);
    ic.SetLEDMatrixState(LED_STATE::ON);  // Enable all LED outputs
    delay(5);
  }
};
