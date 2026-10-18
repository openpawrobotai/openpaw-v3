/*
 * ============================================================
 *  PAWME v2 — Face Animation Test
 * ============================================================
 *
 *  Displays expressive eye animations on the 16x8 RGB LED
 *  matrix (dual IS31FL3733). Switch expressions via Serial.
 *
 *  Board Settings (Arduino IDE):
 *    Board:         XIAO_ESP32S3
 *    PSRAM:         OPI PSRAM
 *    USB CDC On Boot: Enabled
 *
 *  Required Libraries:
 *    None beyond Arduino core and Wire
 *
 *  Serial Commands (115200 baud):
 *    n = Normal    h = Happy    s = Sad     a = Angry
 *    p = Surprised k = Heart    z = Sleepy  w = Wink
 *    b = Force blink
 *    t = Pixel test mode (verify LED mapping)
 *    0 = All off   1 = All on (debug)
 *    +/- = Brightness up/down
 *
 * ============================================================
 */

#include <Wire.h>
#include "face_display.h"
#include "face_expressions.h"

// Pin definitions (PAWME v2)
#define I2C_SDA  5
#define I2C_SCL  6

// ============================================================
//  Globals
// ============================================================

FaceDisplay face;

// Current expression state
ExpressionID currentExpr = EXPR_NORMAL;
uint8_t brightness = 128;

// Animation state machine
enum AnimState {
  ANIM_IDLE,
  ANIM_BLINKING,
  ANIM_TRANSITIONING,
};

AnimState animState = ANIM_IDLE;

// Blink timing
unsigned long nextBlinkTime = 0;
uint8_t blinkFrame = 0;
unsigned long blinkFrameTime = 0;

// Transition timing
unsigned long transStartTime = 0;
ExpressionID pendingExpr = EXPR_NORMAL;
uint8_t transPhase = 0;  // 0 = fade out, 1 = fade in

// ============================================================
//  Display helpers
// ============================================================

void showExpression(ExpressionID id) {
  const Expression &e = EXPRESSIONS[id];
  face.drawExpression(e.leftEye, e.rightEye, e.r, e.g, e.b);
}

void showExpressionScaled(ExpressionID id, uint8_t scale) {
  // Draw expression with brightness scaling (0-255)
  const Expression &e = EXPRESSIONS[id];
  uint8_t r = (uint16_t)e.r * scale / 255;
  uint8_t g = (uint16_t)e.g * scale / 255;
  uint8_t b = (uint16_t)e.b * scale / 255;
  face.clear();
  face.drawBitmap(0, e.leftEye, r, g, b);
  face.drawBitmap(8, e.rightEye, r, g, b);
  face.show();
}

void startTransition(ExpressionID newExpr) {
  if (newExpr == currentExpr && animState == ANIM_IDLE) return;
  pendingExpr = newExpr;
  animState = ANIM_TRANSITIONING;
  transPhase = 0;
  transStartTime = millis();
}

void scheduleNextBlink() {
  nextBlinkTime = millis() + random(3000, 8000);
}

// ============================================================
//  Serial command handler
// ============================================================

void handleSerial() {
  if (!Serial.available()) return;

  char c = Serial.read();
  switch (c) {
    case 'n': startTransition(EXPR_NORMAL);    Serial.println(">> Normal");    break;
    case 'h': startTransition(EXPR_HAPPY);     Serial.println(">> Happy");     break;
    case 's': startTransition(EXPR_SAD);       Serial.println(">> Sad");       break;
    case 'a': startTransition(EXPR_ANGRY);     Serial.println(">> Angry");     break;
    case 'p': startTransition(EXPR_SURPRISED); Serial.println(">> Surprised"); break;
    case 'k': startTransition(EXPR_HEART);     Serial.println(">> Heart");     break;
    case 'z': startTransition(EXPR_SLEEPY);    Serial.println(">> Sleepy");    break;
    case 'w': startTransition(EXPR_WINK);      Serial.println(">> Wink");      break;

    case 'b':
      // Force a blink
      if (animState == ANIM_IDLE) {
        animState = ANIM_BLINKING;
        blinkFrame = 0;
        blinkFrameTime = millis();
        Serial.println(">> Blink!");
      }
      break;

    case 't':
      // Pixel test mode
      Serial.println(">> Entering pixel test mode...");
      face.runPixelTest();
      showExpression(currentExpr);
      Serial.println(">> Back to normal display.");
      scheduleNextBlink();
      break;

    case '0':
      // All off
      face.clear();
      face.show();
      Serial.println(">> All LEDs OFF");
      break;

    case '1':
      // All on (white)
      face.clear();
      for (uint8_t x = 0; x < 16; x++)
        for (uint8_t y = 0; y < 8; y++)
          face.setPixel(x, y, 255, 255, 255);
      face.show();
      Serial.println(">> All LEDs ON (white)");
      break;

    case '+':
      brightness = min(255, brightness + 32);
      face.setBrightness(brightness);
      Serial.printf(">> Brightness: %d\n", brightness);
      break;

    case '-':
      brightness = max(8, brightness - 32);
      face.setBrightness(brightness);
      Serial.printf(">> Brightness: %d\n", brightness);
      break;

    default:
      break;
  }
}

// ============================================================
//  Animation state machine
// ============================================================

void updateAnimation() {
  unsigned long now = millis();

  switch (animState) {

    case ANIM_IDLE:
      // Check if it's time to blink
      if (now >= nextBlinkTime) {
        animState = ANIM_BLINKING;
        blinkFrame = 0;
        blinkFrameTime = now;
      }
      break;

    case ANIM_BLINKING: {
      // Blink animation: 4 frames, ~40ms each
      //   Frame 0: current expression (already showing)
      //   Frame 1: half-closed (BLINK)
      //   Frame 2: fully closed (CLOSED)
      //   Frame 3: half-closed (BLINK) — opening
      //   Then back to current expression
      const unsigned long BLINK_FRAME_MS = 40;

      if (now - blinkFrameTime >= BLINK_FRAME_MS) {
        blinkFrame++;
        blinkFrameTime = now;

        switch (blinkFrame) {
          case 1:
            showExpression(EXPR_BLINK);
            break;
          case 2:
            showExpression(EXPR_CLOSED);
            break;
          case 3:
            showExpression(EXPR_BLINK);
            break;
          case 4:
            // Blink complete — return to current expression
            showExpression(currentExpr);
            animState = ANIM_IDLE;
            scheduleNextBlink();
            break;
        }
      }
      break;
    }

    case ANIM_TRANSITIONING: {
      // Transition: fade out current (100ms) → fade in new (100ms)
      const unsigned long FADE_MS = 100;
      unsigned long elapsed = now - transStartTime;

      if (transPhase == 0) {
        // Fade out
        if (elapsed >= FADE_MS) {
          // Fade out complete — switch expression
          currentExpr = pendingExpr;
          transPhase = 1;
          transStartTime = now;
          showExpressionScaled(currentExpr, 0);
        } else {
          uint8_t scale = 255 - (uint8_t)(255 * elapsed / FADE_MS);
          showExpressionScaled(currentExpr, scale);
        }
      } else {
        // Fade in
        if (elapsed >= FADE_MS) {
          // Transition complete
          showExpression(currentExpr);
          animState = ANIM_IDLE;
          scheduleNextBlink();
          Serial.printf("   Expression: %s\n", EXPRESSIONS[currentExpr].name);
        } else {
          uint8_t scale = (uint8_t)(255 * elapsed / FADE_MS);
          showExpressionScaled(currentExpr, scale);
        }
      }
      break;
    }
  }
}

// ============================================================
//  Setup
// ============================================================

void setup() {
  Serial.begin(115200);
  delay(2000);

  Serial.println();
  Serial.println("================================================");
  Serial.println("  PAWME v2 — Face Animation Test");
  Serial.println("================================================");

  // Initialize I2C
  Wire.begin(I2C_SDA, I2C_SCL);

  // Initialize display
  Serial.println("  Initializing display...");
  face.init(brightness);
  Serial.printf("  IC1 (left)  at 0x%02X\n", face.ic1.GetI2CAddress());
  Serial.printf("  IC2 (right) at 0x%02X\n", face.ic2.GetI2CAddress());

  // Show initial expression
  showExpression(EXPR_NORMAL);
  Serial.println("  Display ready — showing Normal eyes");

  // Schedule first blink
  scheduleNextBlink();

  // Print command menu
  Serial.println();
  Serial.println("  Serial Commands:");
  Serial.println("    n=Normal  h=Happy  s=Sad  a=Angry");
  Serial.println("    p=Surprised  k=Heart  z=Sleepy  w=Wink");
  Serial.println("    b=Blink  t=Pixel test  0=Off  1=On");
  Serial.println("    +/- = Brightness up/down");
  Serial.println("================================================");
  Serial.println();
}

// ============================================================
//  Loop
// ============================================================

void loop() {
  handleSerial();
  updateAnimation();
  delay(5);  // ~200 Hz update rate
}
