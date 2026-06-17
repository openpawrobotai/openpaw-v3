#pragma once

#include <Arduino.h>

// ============================================================
//  Expression Bitmaps — 8x8 per eye, stored in PROGMEM
//
//  Each byte = one row (top to bottom), MSB = leftmost pixel.
//  1 = LED on, 0 = LED off.
//
//  Visual guide (example — NORMAL eye):
//    Row 0: 0b00111100 =  ..####..
//    Row 1: 0b01111110 =  .######.
//    Row 2: 0b11111111 =  ########
//    ...etc
// ============================================================

// --- NORMAL: Round open eyes ---
//  ..####..
//  .######.
//  ########
//  ########
//  ########
//  ########
//  .######.
//  ..####..
static const uint8_t EYE_NORMAL[] PROGMEM = {
  0b00111100,
  0b01111110,
  0b11111111,
  0b11111111,
  0b11111111,
  0b11111111,
  0b01111110,
  0b00111100,
};

// --- HAPPY: Curved upward (^_^) anime eyes ---
//  ..####..
//  .######.
//  ########
//  ########
//  .######.
//  ..####..
//  ...##...
//  ........
static const uint8_t EYE_HAPPY[] PROGMEM = {
  0b00111100,
  0b01111110,
  0b11111111,
  0b11111111,
  0b01111110,
  0b00111100,
  0b00011000,
  0b00000000,
};

// --- SAD: Droopy eyes ---
//  ........
//  ..####..
//  .######.
//  .######.
//  ########
//  ########
//  .######.
//  ..####..
static const uint8_t EYE_SAD[] PROGMEM = {
  0b00000000,
  0b00111100,
  0b01111110,
  0b01111110,
  0b11111111,
  0b11111111,
  0b01111110,
  0b00111100,
};

// --- ANGRY: Left eye (brow HIGH on outer/left, slopes DOWN toward inner/right) ---
//  Brow direction: \  (left eye of angry V-brow)
//  ########
//  #######.
//  ######..
//  ######..
//  ######..
//  ######..
//  .#####..
//  ..###...
static const uint8_t EYE_ANGRY_L[] PROGMEM = {
  0b11111111,
  0b11111110,
  0b11111100,
  0b11111100,
  0b11111100,
  0b11111100,
  0b01111100,
  0b00111000,
};

// --- ANGRY: Right eye (brow slopes DOWN from inner/left, HIGH on outer/right) ---
//  Brow direction: /  (right eye of angry V-brow)
//  ########
//  .#######
//  ..######
//  ..######
//  ..######
//  ..######
//  ..#####.
//  ...###..
static const uint8_t EYE_ANGRY_R[] PROGMEM = {
  0b11111111,
  0b01111111,
  0b00111111,
  0b00111111,
  0b00111111,
  0b00111111,
  0b00111110,
  0b00011100,
};

// --- BLINK: Half-closed (mid-blink transition) ---
//  ........
//  ........
//  ..####..
//  .######.
//  .######.
//  ..####..
//  ........
//  ........
static const uint8_t EYE_BLINK[] PROGMEM = {
  0b00000000,
  0b00000000,
  0b00111100,
  0b01111110,
  0b01111110,
  0b00111100,
  0b00000000,
  0b00000000,
};

// --- CLOSED: Fully closed (thin line) ---
//  ........
//  ........
//  ........
//  .######.
//  .######.
//  ........
//  ........
//  ........
static const uint8_t EYE_CLOSED[] PROGMEM = {
  0b00000000,
  0b00000000,
  0b00000000,
  0b01111110,
  0b01111110,
  0b00000000,
  0b00000000,
  0b00000000,
};

// --- SURPRISED: Wide open circles ---
//  .######.
//  ########
//  ##....##
//  #......#
//  #......#
//  ##....##
//  ########
//  .######.
static const uint8_t EYE_SURPRISED[] PROGMEM = {
  0b01111110,
  0b11111111,
  0b11000011,
  0b10000001,
  0b10000001,
  0b11000011,
  0b11111111,
  0b01111110,
};

// --- HEART: Heart shape (centered) ---
//  .##..##.
//  ########
//  ########
//  ########
//  .######.
//  ..####..
//  ...##...
//  ........
static const uint8_t EYE_HEART[] PROGMEM = {
  0b01100110,
  0b11111111,
  0b11111111,
  0b11111111,
  0b01111110,
  0b00111100,
  0b00011000,
  0b00000000,
};

// --- SLEEPY: Half-closed droopy eyes ---
//  ........
//  ........
//  ########
//  ########
//  ########
//  .######.
//  ..####..
//  ........
static const uint8_t EYE_SLEEPY[] PROGMEM = {
  0b00000000,
  0b00000000,
  0b11111111,
  0b11111111,
  0b11111111,
  0b01111110,
  0b00111100,
  0b00000000,
};

// ============================================================
//  Expression struct — combines both eyes + default color
// ============================================================
struct Expression {
  const uint8_t *leftEye;
  const uint8_t *rightEye;
  uint8_t r, g, b;
  const char *name;
};

// Expression table (index matches enum below)
enum ExpressionID {
  EXPR_NORMAL = 0,
  EXPR_HAPPY,
  EXPR_SAD,
  EXPR_ANGRY,
  EXPR_SURPRISED,
  EXPR_HEART,
  EXPR_SLEEPY,
  EXPR_WINK,
  EXPR_BLINK,
  EXPR_CLOSED,
  EXPR_COUNT  // total number of expressions
};

static const Expression EXPRESSIONS[] = {
  { EYE_NORMAL,    EYE_NORMAL,    255, 255, 255, "Normal"    },  // White
  { EYE_HAPPY,     EYE_HAPPY,     255, 200,   0, "Happy"     },  // Yellow
  { EYE_SAD,       EYE_SAD,         0, 100, 255, "Sad"       },  // Blue
  { EYE_ANGRY_L,   EYE_ANGRY_R,   255,   0,   0, "Angry"     },  // Red
  { EYE_SURPRISED, EYE_SURPRISED, 255, 255, 255, "Surprised" },  // White
  { EYE_HEART,     EYE_HEART,     255,  50, 100, "Heart"     },  // Pink
  { EYE_SLEEPY,    EYE_SLEEPY,    100, 100, 255, "Sleepy"    },  // Soft blue
  { EYE_NORMAL,    EYE_CLOSED,    255, 255, 255, "Wink"      },  // Left open, right closed
  { EYE_BLINK,     EYE_BLINK,     255, 255, 255, "Blink"     },  // Transition frame
  { EYE_CLOSED,    EYE_CLOSED,    255, 255, 255, "Closed"    },  // Fully closed
};
