// OpenPaw V3 RGB LED face — a 16x8 RGB matrix driven by two IS31FL3733 ICs on
// the shared I2C bus (left half = 0x50, right half = 0x5F). Each pixel uses
// three SW lines (R/G/B) with per-channel PWM, so the face is full colour.
//
// Ported to ESP-IDF from the Arduino reference (PAWME_FIRMWARE_2: IS31FL3733 +
// face_display.h). Coordinates: x = 0..15 (0..7 left eye/IC1, 8..15 right/IC2),
// y = 0..7.
#pragma once

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

// Initialise both IS31FL3733 ICs over the shared I2C bus and clear the face.
// brightness = global current control (0..255). Returns true only if both ICs
// were detected and initialised.
bool face_init(uint8_t brightness);

// True if both face ICs responded at init.
bool face_present(void);

// Set the global brightness (IS31FL3733 GCC register), 0..255.
void face_set_brightness(uint8_t value);

// --- framebuffer ops (call face_show() to push to the panel) ---
void face_clear(void);                                            // all black
void face_fill(uint8_t r, uint8_t g, uint8_t b);                  // solid colour
void face_set_pixel(int x, int y, uint8_t r, uint8_t g, uint8_t b); // x:0..15 y:0..7
void face_show(void);                                             // flush both ICs

// Draw two 8x8 1-bpp eye bitmaps (8 bytes each; per row MSB = leftmost) in one
// colour, then flush. Pass NULL for an eye to leave it dark.
void face_draw_eyes(const uint8_t *left_eye, const uint8_t *right_eye,
                    uint8_t r, uint8_t g, uint8_t b);

// Draw a full 16x8 RGB frame (384 bytes, row-major (y*16+x)*3) with the eye
// transpose/flip correction, then flush. Used by the expression frames.
void face_draw_rgb_frame(const uint8_t *data);

// Show a named expression on the face. Returns false for an unknown name.
// Known: center/neutral, up, down, left, right, happy/bliss, heart/love.
bool face_show_expression(const char *name);

// One-shot colour proof: flash red, green, blue, then show open eyes in cyan.
// Blocks ~1s; handy at boot to confirm the panel + RGB channels work.
void face_selftest(void);

#ifdef __cplusplus
}
#endif
