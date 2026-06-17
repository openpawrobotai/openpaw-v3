/*
 * ============================================================
 *  PAWME v2 — Hardware Bring-Up Test
 * ============================================================
 *
 *  Runs each hardware component test sequentially and reports
 *  PASS/FAIL via Serial Monitor (115200 baud).
 *
 *  Board Settings (Arduino IDE):
 *    Board:         XIAO_ESP32S3
 *    PSRAM:         OPI PSRAM
 *    USB CDC On Boot: Enabled
 *
 *  Required Libraries (install via Arduino Library Manager):
 *    - ESP32Servo
 *    - DFRobot_MLX90614
 *
 *  NOTE: IS31FL3733 driver is included in this sketch folder.
 *        DFRobot_VL53L0X is NOT used here to avoid I2C address
 *        conflict with IS31FL3733 #1 (both at 0x50). VL53L0X is
 *        verified via raw register read at its default 0x29.
 *
 * ============================================================
 *  !!! SERVO SAFETY — READ THIS !!!
 *
 *  The head-tilt servo is mechanically constrained.
 *  PWM range is LOCKED to 1400 - 1800 microseconds.
 *
 *    1400 us = TOP_MOST    (upper mechanical limit)
 *    1600 us = CENTER      (neutral position)
 *    1800 us = BOTTOM_MOST (lower mechanical limit)
 *
 *  NEVER command values outside this range.
 *  Doing so WILL damage the mechanism.
 * ============================================================
 */

#include <Wire.h>
#include <ESP32Servo.h>
#include "esp_camera.h"
#include "ESP_I2S.h"
#include <DFRobot_MLX90614.h>
#include "IS31FL3733.h"

using namespace IS31FL3733;

// ============================================================
//  PIN DEFINITIONS — PAWME v2 Schematic
// ============================================================

// Motors (DRV8833 Dual H-Bridge)
#define MOTOR_A_IN1   1   // Left Motor Forward
#define MOTOR_A_IN2   2   // Left Motor Reverse
#define MOTOR_B_IN1   4   // Right Motor Forward
#define MOTOR_B_IN2   3   // Right Motor Reverse

// I2C Bus
#define I2C_SDA       5
#define I2C_SCL       6

// Servo (Head Tilt)
#define SERVO_PIN     43
// *** CRITICAL MECHANICAL LIMITS — DO NOT MODIFY ***
#define SERVO_MIN_US  1400  // TOP_MOST — upper mechanical limit
#define SERVO_CTR_US  1600  // CENTER — neutral position
#define SERVO_MAX_US  1800  // BOTTOM_MOST — lower mechanical limit

// Speaker (MAX98357 via I2S)
#define SPK_BCLK      7
#define SPK_WS        8
#define SPK_DOUT      44

// Microphone (PDM)
#define MIC_DATA      41
#define MIC_CLK       42

// Laser (MOSFET-switched)
#define LASER_PIN     9

// Camera (XIAO ESP32S3 Sense onboard)
#define CAM_XCLK      10
#define CAM_SIOD       40
#define CAM_SIOC       39
#define CAM_Y9         48
#define CAM_Y8         11
#define CAM_Y7         12
#define CAM_Y6         14
#define CAM_Y5         16
#define CAM_Y4         18
#define CAM_Y3         17
#define CAM_Y2         15
#define CAM_VSYNC      38
#define CAM_HREF       47
#define CAM_PCLK       13

// I2C Device Addresses
#define ADDR_DISPLAY1   0x50  // IS31FL3733 #1 (ADDR1=GND, ADDR2=GND)
#define ADDR_DISPLAY2   0x5F  // IS31FL3733 #2 (ADDR1=VCC, ADDR2=VCC)
#define ADDR_VL53L0X    0x29  // VL53L0X default
#define ADDR_MLX90614   0x5A  // MLX90614 default

// ============================================================
//  GLOBALS
// ============================================================

// I2C callbacks for IS31FL3733 driver
uint8_t i2c_read_cb(const uint8_t i2c_addr, const uint8_t reg_addr,
                     uint8_t *buffer, const uint8_t length);
uint8_t i2c_write_cb(const uint8_t i2c_addr, const uint8_t reg_addr,
                      const uint8_t *buffer, const uint8_t count);

// Display drivers — two IS31FL3733 ICs
IS31FL3733Driver display1(ADDR::GND, ADDR::GND, &i2c_read_cb, &i2c_write_cb);
IS31FL3733Driver display2(ADDR::VCC, ADDR::VCC, &i2c_read_cb, &i2c_write_cb);

// Sensors
DFRobot_MLX90614_I2C tempSensor;

// Servo
Servo headServo;

// Test counters
int testsPassed = 0;
int testsFailed = 0;

// ============================================================
//  I2C CALLBACKS (for IS31FL3733 driver)
// ============================================================

uint8_t i2c_read_cb(const uint8_t i2c_addr, const uint8_t reg_addr,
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

uint8_t i2c_write_cb(const uint8_t i2c_addr, const uint8_t reg_addr,
                      const uint8_t *buffer, const uint8_t count) {
  Wire.beginTransmission(i2c_addr);
  Wire.write(reg_addr);
  Wire.write(buffer, count);
  return Wire.endTransmission();
}

// ============================================================
//  HELPERS
// ============================================================

void report(const char *name, bool pass) {
  Serial.printf("  %s %s\n", pass ? "[PASS]" : "[FAIL]", name);
  if (pass) testsPassed++;
  else testsFailed++;
}

void stopMotors() {
  digitalWrite(MOTOR_A_IN1, LOW);
  digitalWrite(MOTOR_A_IN2, LOW);
  digitalWrite(MOTOR_B_IN1, LOW);
  digitalWrite(MOTOR_B_IN2, LOW);
}

// ============================================================
//  TEST 1: I2C Bus Scan
// ============================================================

void test_i2c_scan() {
  Serial.println("\n=== TEST 1: I2C Bus Scan ===");

  bool f1 = false, f2 = false, f3 = false, f4 = false;
  int count = 0;

  for (uint8_t a = 1; a < 127; a++) {
    Wire.beginTransmission(a);
    if (Wire.endTransmission() == 0) {
      Serial.printf("  Device at 0x%02X", a);
      if (a == ADDR_DISPLAY1) { f1 = true; Serial.print(" -- IS31FL3733 #1"); }
      if (a == ADDR_DISPLAY2) { f2 = true; Serial.print(" -- IS31FL3733 #2"); }
      if (a == ADDR_VL53L0X)  { f3 = true; Serial.print(" -- VL53L0X"); }
      if (a == ADDR_MLX90614) { f4 = true; Serial.print(" -- MLX90614"); }
      Serial.println();
      count++;
    }
  }

  Serial.printf("  Total: %d device(s), expected 4\n", count);
  report("IS31FL3733 #1 (0x50)", f1);
  report("IS31FL3733 #2 (0x5F)", f2);
  report("VL53L0X (0x29)", f3);
  report("MLX90614 (0x5A)", f4);
}

// ============================================================
//  TEST 2: VL53L0X Distance Sensor
// ============================================================

void test_distance() {
  Serial.println("\n=== TEST 2: VL53L0X Distance Sensor ===");

  // Read model identification register (0xC0) — should return 0xEE
  Wire.beginTransmission(ADDR_VL53L0X);
  Wire.write(0xC0);
  if (Wire.endTransmission() != 0) {
    report("VL53L0X communication", false);
    return;
  }

  Wire.requestFrom((uint8_t)ADDR_VL53L0X, (uint8_t)1);
  if (Wire.available() == 0) {
    report("VL53L0X register read", false);
    return;
  }

  uint8_t modelId = Wire.read();
  Serial.printf("  Model ID: 0x%02X (expected 0xEE)\n", modelId);
  report("VL53L0X identification", modelId == 0xEE);

  // Read module revision (0xC1) as additional check
  Wire.beginTransmission(ADDR_VL53L0X);
  Wire.write(0xC1);
  Wire.endTransmission();
  Wire.requestFrom((uint8_t)ADDR_VL53L0X, (uint8_t)1);
  if (Wire.available()) {
    uint8_t rev = Wire.read();
    Serial.printf("  Module revision: 0x%02X\n", rev);
  }
}

// ============================================================
//  TEST 3: MLX90614 Temperature Sensor
// ============================================================

void test_temperature() {
  Serial.println("\n=== TEST 3: MLX90614 Temperature Sensor ===");

  if (tempSensor.begin() != 0) {
    report("MLX90614 initialization", false);
    return;
  }
  report("MLX90614 initialization", true);

  tempSensor.enterSleepMode(false);
  delay(250);

  float ambient = tempSensor.getAmbientTempCelsius();
  float object  = tempSensor.getObjectTempCelsius();

  Serial.printf("  Ambient: %.1f C\n", ambient);
  Serial.printf("  Object:  %.1f C\n", object);

  // Sanity check: reasonable room temperature range
  bool validAmbient = (ambient > -10 && ambient < 60);
  bool validObject  = (object > -10 && object < 200);

  report("MLX90614 ambient temp in range", validAmbient);
  report("MLX90614 object temp in range", validObject);
}

// ============================================================
//  TEST 4: LED Display (Dual IS31FL3733)
// ============================================================

void initSingleDisplay(IS31FL3733Driver &disp, const char *label) {
  Serial.printf("  Init %s at 0x%02X\n", label, disp.GetI2CAddress());

  // Reset the IC by reading the reset register
  disp.Init();
  delay(10);

  // Configure pull-up/pull-down resistors — REQUIRED for proper LED drive
  disp.SetSWPUR(RESISTOR::RESISTOR_32K);   // SW pull-up resistor
  disp.SetCSPDR(RESISTOR::RESISTOR_32K);   // CS pull-down resistor
  delay(5);

  // Set global current and PWM to max
  disp.SetGCC(255);
  disp.SetLEDMatrixPWM(255);
  delay(5);

  // Turn on all LEDs
  disp.SetLEDMatrixState(LED_STATE::ON);
  delay(5);

  // Read back GCC to verify writes are working
  uint8_t gcc_readback = disp.ReadPagedReg(PAGEDREGISTER::GCC);
  Serial.printf("  %s GCC readback: %d (expected 255)\n", label, gcc_readback);
}

void test_display() {
  Serial.println("\n=== TEST 4: LED Display (Dual IS31FL3733) ===");

  // Initialize IC1 (0x50)
  initSingleDisplay(display1, "IC1");
  bool ic1_ok = (display1.ReadPagedReg(PAGEDREGISTER::GCC) == 255);
  report("IS31FL3733 #1 — ALL LEDs ON (check half 1)", ic1_ok);

  delay(100);  // Gap between IC inits

  // Initialize IC2 (0x5F)
  initSingleDisplay(display2, "IC2");
  bool ic2_ok = (display2.ReadPagedReg(PAGEDREGISTER::GCC) == 255);
  report("IS31FL3733 #2 — ALL LEDs ON (check half 2)", ic2_ok);

  Serial.println("  >> LOOK AT THE FACE: ALL LEDs on BOTH halves should glow!");
  Serial.println("  >> LEDs will stay on for 5 seconds...");
  delay(5000);
}

// ============================================================
//  TEST 5: Camera
// ============================================================

void test_camera() {
  Serial.println("\n=== TEST 5: Camera (XIAO ESP32S3 Sense) ===");

  camera_config_t config;
  config.ledc_channel = LEDC_CHANNEL_0;
  config.ledc_timer   = LEDC_TIMER_0;
  config.pin_d0       = CAM_Y2;
  config.pin_d1       = CAM_Y3;
  config.pin_d2       = CAM_Y4;
  config.pin_d3       = CAM_Y5;
  config.pin_d4       = CAM_Y6;
  config.pin_d5       = CAM_Y7;
  config.pin_d6       = CAM_Y8;
  config.pin_d7       = CAM_Y9;
  config.pin_xclk     = CAM_XCLK;
  config.pin_pclk     = CAM_PCLK;
  config.pin_vsync    = CAM_VSYNC;
  config.pin_href     = CAM_HREF;
  config.pin_sccb_sda = CAM_SIOD;
  config.pin_sccb_scl = CAM_SIOC;
  config.pin_pwdn     = -1;
  config.pin_reset    = -1;
  config.xclk_freq_hz = 20000000;
  config.pixel_format = PIXFORMAT_JPEG;
  config.grab_mode    = CAMERA_GRAB_LATEST;
  config.fb_location  = CAMERA_FB_IN_PSRAM;
  config.jpeg_quality = 12;
  config.fb_count     = 1;

  if (psramFound()) {
    config.frame_size = FRAMESIZE_VGA;
  } else {
    config.frame_size  = FRAMESIZE_QVGA;
    config.fb_location = CAMERA_FB_IN_DRAM;
  }

  esp_err_t err = esp_camera_init(&config);
  if (err != ESP_OK) {
    Serial.printf("  Camera init error: 0x%x\n", err);
    report("Camera initialization", false);
    return;
  }
  report("Camera initialization", true);

  // Capture one frame
  camera_fb_t *fb = esp_camera_fb_get();
  if (fb && fb->len > 0) {
    Serial.printf("  Captured: %dx%d, %d bytes (JPEG)\n",
                  fb->width, fb->height, fb->len);
    report("Camera frame capture", true);
    esp_camera_fb_return(fb);
  } else {
    report("Camera frame capture", false);
  }

  esp_camera_deinit();
}

// ============================================================
//  TEST 6: Microphone (PDM)
// ============================================================

void test_microphone() {
  Serial.println("\n=== TEST 6: Microphone (PDM) ===");

  I2SClass mic;
  mic.setPinsPdmRx(MIC_CLK, MIC_DATA);

  if (!mic.begin(I2S_MODE_PDM_RX, 4000, I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO)) {
    report("Microphone initialization", false);
    return;
  }
  report("Microphone initialization", true);

  delay(100);  // Let mic settle

  uint8_t buf[1024];
  size_t bytesRead = mic.readBytes((char *)buf, sizeof(buf));

  uint32_t sum = 0;
  for (size_t i = 0; i < bytesRead; i++) sum += buf[i];
  uint32_t avg = bytesRead > 0 ? sum / bytesRead : 0;

  Serial.printf("  Recorded %d bytes, avg value: %d\n", (int)bytesRead, avg);
  report("Microphone data capture", bytesRead > 0 && sum > 0);

  mic.end();
}

// ============================================================
//  TEST 7: Speaker (MAX98357 via I2S)
// ============================================================

void test_speaker() {
  Serial.println("\n=== TEST 7: Speaker (MAX98357) ===");

  I2SClass spk;
  spk.setPins(SPK_BCLK, SPK_WS, SPK_DOUT);

  const int sampleRate = 16000;
  if (!spk.begin(I2S_MODE_STD, sampleRate, I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO)) {
    report("Speaker initialization", false);
    return;
  }
  report("Speaker initialization", true);

  // Generate 1kHz square wave for 3 seconds at max volume using BUFFERED writes
  Serial.println("  Playing 1kHz tone for 3 seconds — LISTEN!");
  const int durationSec   = 3;
  const int bufSamples    = 512;   // write 512 samples per I2S write call
  const int totalSamples  = sampleRate * durationSec;
  const int halfPeriod    = sampleRate / (1000 * 2);  // samples per half-cycle for 1kHz

  int16_t buf[bufSamples];

  for (int written = 0; written < totalSamples; written += bufSamples) {
    int count = totalSamples - written;
    if (count > bufSamples) count = bufSamples;
    for (int i = 0; i < count; i++) {
      buf[i] = (((written + i) / halfPeriod) % 2 == 0) ? 32000 : -32000;
    }
    spk.write((uint8_t *)buf, count * sizeof(int16_t));
  }

  report("Speaker tone output (verify you heard a loud beep)", true);
  spk.end();
}

// ============================================================
//  TEST 8: Laser Module
// ============================================================

void test_laser() {
  Serial.println("\n=== TEST 8: Laser Module ===");

  ledcAttachChannel(LASER_PIN, 1000, 8, 0);  // 1kHz, 8-bit, channel 0

  // Fade up
  Serial.println("  Laser fading up...");
  for (int d = 0; d <= 255; d += 5) {
    ledcWriteChannel(0, d);
    delay(8);
  }

  // Hold at full brightness briefly
  delay(200);

  // Fade down
  Serial.println("  Laser fading down...");
  for (int d = 255; d >= 0; d -= 5) {
    ledcWriteChannel(0, d);
    delay(8);
  }

  ledcWriteChannel(0, 0);
  ledcDetach(LASER_PIN);

  report("Laser PWM fade (verify visible red dot)", true);
}

// ============================================================
//  TEST 9: Servo (Head Tilt)
//  *** RANGE LOCKED: 1400 - 1800 us ***
// ============================================================

void test_servo() {
  Serial.println("\n=== TEST 9: Servo (Head Tilt) ===");
  Serial.println("  *** LIMITS ACTIVE: 1400 - 1800 us ***");

  ESP32PWM::allocateTimer(2);
  headServo.setPeriodHertz(50);
  headServo.attach(SERVO_PIN, SERVO_MIN_US, SERVO_MAX_US);

  // Step 1: Go to center
  Serial.println("  Moving to CENTER (1600 us)...");
  headServo.writeMicroseconds(SERVO_CTR_US);
  delay(1000);

  // Step 2: Slow sweep center -> bottom (1600 -> 1800)
  Serial.println("  Sweeping to BOTTOM (1800 us)...");
  for (int us = SERVO_CTR_US; us <= SERVO_MAX_US; us += 2) {
    headServo.writeMicroseconds(constrain(us, SERVO_MIN_US, SERVO_MAX_US));
    delay(15);
  }
  delay(500);

  // Step 3: Slow sweep bottom -> top (1800 -> 1400)
  Serial.println("  Sweeping to TOP (1400 us)...");
  for (int us = SERVO_MAX_US; us >= SERVO_MIN_US; us -= 2) {
    headServo.writeMicroseconds(constrain(us, SERVO_MIN_US, SERVO_MAX_US));
    delay(15);
  }
  delay(500);

  // Step 4: Return to center
  Serial.println("  Returning to CENTER...");
  for (int us = SERVO_MIN_US; us <= SERVO_CTR_US; us += 2) {
    headServo.writeMicroseconds(constrain(us, SERVO_MIN_US, SERVO_MAX_US));
    delay(15);
  }
  delay(500);

  headServo.detach();
  report("Servo full sweep (1400-1800 us, verify head tilted)", true);
}

// ============================================================
//  TEST 10: Motors (DRV8833)
// ============================================================

void test_motors() {
  Serial.println("\n=== TEST 10: Motors (DRV8833) ===");
  Serial.println("  ************************************");
  Serial.println("  *  WARNING: WHEELS WILL SPIN!      *");
  Serial.println("  *  Hold the robot securely or      *");
  Serial.println("  *  lift it off the surface!         *");
  Serial.println("  ************************************");
  Serial.println("  Starting in 5 seconds...");
  delay(5000);

  // Re-configure motor pins fresh (in case earlier tests affected them)
  pinMode(MOTOR_A_IN1, OUTPUT);
  pinMode(MOTOR_A_IN2, OUTPUT);
  pinMode(MOTOR_B_IN1, OUTPUT);
  pinMode(MOTOR_B_IN2, OUTPUT);
  stopMotors();
  delay(100);

  // Diagnostic: verify GPIOs can be driven
  digitalWrite(MOTOR_A_IN1, HIGH);
  Serial.printf("  GPIO%d (MOTOR_A_IN1) set HIGH, read back: %d\n", MOTOR_A_IN1, digitalRead(MOTOR_A_IN1));
  digitalWrite(MOTOR_A_IN1, LOW);
  digitalWrite(MOTOR_B_IN1, HIGH);
  Serial.printf("  GPIO%d (MOTOR_B_IN1) set HIGH, read back: %d\n", MOTOR_B_IN1, digitalRead(MOTOR_B_IN1));
  digitalWrite(MOTOR_B_IN1, LOW);
  delay(100);

  // Left motor forward (5 seconds)
  Serial.println("  Left motor  -> FORWARD (5 sec)");
  digitalWrite(MOTOR_A_IN1, HIGH);
  digitalWrite(MOTOR_A_IN2, LOW);
  delay(5000);
  stopMotors();
  delay(1000);

  // Left motor reverse (5 seconds)
  Serial.println("  Left motor  -> REVERSE (5 sec)");
  digitalWrite(MOTOR_A_IN1, LOW);
  digitalWrite(MOTOR_A_IN2, HIGH);
  delay(5000);
  stopMotors();
  delay(1000);

  // Right motor forward (5 seconds)
  Serial.println("  Right motor -> FORWARD (5 sec)");
  digitalWrite(MOTOR_B_IN1, HIGH);
  digitalWrite(MOTOR_B_IN2, LOW);
  delay(5000);
  stopMotors();
  delay(1000);

  // Right motor reverse (5 seconds)
  Serial.println("  Right motor -> REVERSE (5 sec)");
  digitalWrite(MOTOR_B_IN1, LOW);
  digitalWrite(MOTOR_B_IN2, HIGH);
  delay(5000);
  stopMotors();

  // Both motors forward together (5 seconds)
  Serial.println("  Both motors -> FORWARD (5 sec)");
  digitalWrite(MOTOR_A_IN1, HIGH);
  digitalWrite(MOTOR_A_IN2, LOW);
  digitalWrite(MOTOR_B_IN1, HIGH);
  digitalWrite(MOTOR_B_IN2, LOW);
  delay(5000);
  stopMotors();

  report("Left motor forward/reverse", true);
  report("Right motor forward/reverse", true);
  report("Both motors forward", true);
  Serial.println("  >> Verify: each wheel spun in both directions");
}

// ============================================================
//  SETUP — Run all tests
// ============================================================

void setup() {
  Serial.begin(115200);
  delay(3000);  // Time to open Serial Monitor

  Serial.println();
  Serial.println("================================================");
  Serial.println("  PAWME v2 -- Hardware Bring-Up Test");
  Serial.println("================================================");
  Serial.printf("  PSRAM:     %s", psramFound() ? "Yes" : "NO!");
  if (psramFound()) Serial.printf(" (%d KB)", ESP.getPsramSize() / 1024);
  Serial.println();
  Serial.printf("  Free heap: %d KB\n", ESP.getFreeHeap() / 1024);
  Serial.println("================================================");

  // Pre-claim motor GPIOs immediately (prevent other peripherals from grabbing them)
  pinMode(MOTOR_A_IN1, OUTPUT);
  pinMode(MOTOR_A_IN2, OUTPUT);
  pinMode(MOTOR_B_IN1, OUTPUT);
  pinMode(MOTOR_B_IN2, OUTPUT);
  stopMotors();

  // Initialize I2C bus
  Wire.begin(I2C_SDA, I2C_SCL);

  // Run all tests in sequence
  test_i2c_scan();        // 1. Scan for all I2C devices
  test_distance();        // 2. VL53L0X identification
  test_temperature();     // 3. MLX90614 temp reading
  test_display();         // 4. Both IS31FL3733 ICs
  test_camera();          // 5. Camera init + capture
  test_microphone();      // 6. PDM mic recording
  test_speaker();         // 7. I2S speaker tone
  test_laser();           // 8. Laser PWM fade
  test_servo();           // 9. Head tilt (1400-1800us ONLY)
  test_motors();          // 10. DRV8833 motor spin

  // Print summary
  Serial.println();
  Serial.println("================================================");
  Serial.println("  TEST SUMMARY");
  Serial.println("================================================");
  Serial.printf("  PASSED: %d\n", testsPassed);
  Serial.printf("  FAILED: %d\n", testsFailed);
  Serial.println("------------------------------------------------");
  if (testsFailed == 0) {
    Serial.println("  >> ALL TESTS PASSED <<");
  } else {
    Serial.printf("  >> %d TEST(S) FAILED — check connections <<\n", testsFailed);
  }
  Serial.println("================================================");
  Serial.println();
  Serial.println("  Bring-up complete. Display LEDs should remain on.");
  Serial.println("  Reset board to run again.");
}

// ============================================================
//  LOOP — Nothing (tests run once in setup)
// ============================================================

void loop() {
  // Bring-up test runs once. Reset to re-run.
}
