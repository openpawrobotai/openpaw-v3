/*
 * PAWME Remote Control Test Firmware v2
 *
 * Board: XIAO ESP32S3 Sense
 * Motor Driver: DRV8833 (dual H-bridge)
 * Servo: Head tilt on GPIO43
 *
 * Features:
 *   - WiFi AP mode (PAWME-Robot / pawme1234)
 *   - Live MJPEG camera stream on port 81
 *   - Full-screen landscape UI with controls overlaid on video
 *   - Left thumb: vertical slider for drive forward/backward
 *   - Right thumb: 2D joystick for turn (X) + camera tilt (Y)
 *   - Multi-touch support (both thumbs simultaneously)
 *   - Auto-stop safety timeout
 *   - FM synth sci-fi motor sound engine (speaker tracks motor RPM)
 *
 * Arduino IDE Settings:
 *   Board: XIAO_ESP32S3
 *   PSRAM: OPI PSRAM
 *   USB CDC On Boot: Enabled
 *
 * LEDC Channel Allocation:
 *   Ch 0-3 / Timer 0: Motor PWM (1kHz, 8-bit) via Arduino ledcAttach
 *   Ch 4   / Timer 1: Camera XCLK (20MHz) via esp_camera driver
 *   Ch 5   / Timer 2: Servo PWM (50Hz, 12-bit) via ESP-IDF LEDC direct
 */

#include "esp_camera.h"
#include "esp_http_server.h"
#include <WiFi.h>
#include "esp_wifi.h"
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <Wire.h>
#include <DFRobot_MLX90614.h>
#include "DFRobot_VL53L0X.h"
#include <ESP_I2S.h>
#include <math.h>
#include <Preferences.h>
#include <WiFiClientSecure.h>
// HTTPClient removed — AI pipeline uses raw WiFiClientSecure for TLS reuse
#include "mbedtls/base64.h"
#include "face_display.h"
#include "boot_expressions.h"
#include "joystick_expressions.h"
#include "expr_look_center_to_bliss.h"
#include "pawme_icon.h"

// ==================== WiFi Config ====================
const char* AP_SSID = "PAWME-Robot";
const char* AP_PASS = "pawme1234";

// WiFi STA — multiple saved networks from NVS
#define MAX_WIFI_NETWORKS 5
struct WifiNetwork { char ssid[33]; char pass[65]; };
WifiNetwork savedNetworks[MAX_WIFI_NETWORKS];
int savedNetworkCount = 0;
bool wifiSTAConnected = false;
int connectedNetworkIdx = -1;
Preferences wifiPrefs;

// OpenAI API Key — REPLACE WITH YOUR OWN KEY BEFORE FLASHING
// Get one at: https://platform.openai.com/api-keys
String openaiKey = "sk-proj-REPLACE_WITH_YOUR_OPENAI_API_KEY";
String ttsVoice = "alloy";  // TTS voice (changeable from Settings)

// ==================== Camera Pins (XIAO ESP32S3 Sense) ====================
#define PWDN_GPIO_NUM     -1
#define RESET_GPIO_NUM    -1
#define XCLK_GPIO_NUM     10
#define SIOD_GPIO_NUM     40
#define SIOC_GPIO_NUM     39
#define Y9_GPIO_NUM       48
#define Y8_GPIO_NUM       11
#define Y7_GPIO_NUM       12
#define Y6_GPIO_NUM       14
#define Y5_GPIO_NUM       16
#define Y4_GPIO_NUM       18
#define Y3_GPIO_NUM       17
#define Y2_GPIO_NUM       15
#define VSYNC_GPIO_NUM    38
#define HREF_GPIO_NUM     47
#define PCLK_GPIO_NUM     13

// ==================== Motor Pins (DRV8833) ====================
#define MOTOR_A_FWD  1   // GPIO1 - Left motor forward (AIN1)
#define MOTOR_A_REV  2   // GPIO2 - Left motor reverse (AIN2)
#define MOTOR_B_FWD  4   // GPIO4 - Right motor forward (BIN1)
#define MOTOR_B_REV  3   // GPIO3 - Right motor reverse (BIN2)

// ==================== Motor PWM Config ====================
#define MOTOR_PWM_FREQ  1000
#define MOTOR_PWM_RES   8

// ==================== Servo Config (Head Tilt) ====================
#define SERVO_PIN       43
#define SERVO_FREQ      50     // 50Hz standard servo
#define SERVO_RES       14     // 14-bit for fine resolution
#define SERVO_MIN_US    2150   // TOP_MOST (look up) - do NOT go below
#define SERVO_MAX_US    2700   // BOTTOM_MOST (look down) - do NOT go above
#define SERVO_CENTER_US 2425   // midpoint of 2150-2700

// ==================== I2C / Temperature Sensor ====================
#define I2C_SDA  5   // GPIO5
#define I2C_SCL  6   // GPIO6
DFRobot_MLX90614_I2C tempSensor;
bool tempSensorOk = false;
float lastAmbientC = 0;
float lastObjectC = 0;

// ==================== Distance Sensor (VL53L0X) ====================
DFRobot_VL53L0X distSensor;
bool distSensorOk = false;
int lastDistMM = 0;

// ==================== LED Face Display ====================
FaceDisplay face;
bool displayOk = false;

// ==================== Laser ====================
#define LASER_PIN  9   // GPIO9

// ==================== Speaker (MAX98357 I2S) ====================
#define I2S_DOUT  44  // GPIO44 - I2S data out
#define I2S_BCLK  7   // GPIO7  - I2S bit clock
#define I2S_LRC   8   // GPIO8  - I2S word select
#define HORN_SAMPLE_RATE 16000

I2SClass speaker;
bool speakerOk = false;
bool hornPlaying = false;

// ==================== FM Synth Sound Engine Config ====================
#define SND_BUF_SIZE      256    // I2S write buffer (samples)
#define SND_SAMPLE_RATE   16000  // same as horn
#define SND_MIN_FREQ      80.0f  // Hz at lowest motor speed (deep gentle hum)
#define SND_MAX_FREQ      350.0f // Hz at full speed (warm mid-range, never shrill)
#define SND_MIN_AMP       0.0f
#define SND_MAX_AMP       4000.0f // softer than horn (6000), gentle presence
#define SND_FADE_IN_SPEED 30     // motor speed threshold for full fade-in
#define SND_MOD_RATIO_FWD 1.5f   // forward: non-integer ratio (warm, smooth)
#define SND_MOD_RATIO_REV 2.0f   // reverse: integer ratio (slightly hollow)
#define SND_MOD_IDX_MIN   0.3f   // modulation index at low speed (nearly pure sine)
#define SND_MOD_IDX_MAX   1.8f   // modulation index at full speed (gentle shimmer, not harsh)
#define SND_WOBBLE_HZ     2.5f   // turning wobble rate (slower = more relaxing)
#define SND_WOBBLE_DEPTH  4.0f   // max ±Hz wobble when turning
#define SND_SMOOTH_FACTOR 0.04f  // slower interpolation (smoother transitions)

// Sound engine globals
volatile int motorLeftSpeed  = 0;    // -255 to 255, set by setMotors()
volatile int motorRightSpeed = 0;    // -255 to 255, set by setMotors()
volatile bool soundEnabled   = true; // UI toggle
TaskHandle_t soundTaskHandle = NULL;

// ==================== Safety ====================
#define MOTOR_TIMEOUT_MS 2000
#define MOTOR_MIN_PCT    40   // minimum motor power % to overcome static friction (0-100)
#define MOTOR_KICK_PCT   80   // kick-start burst power % (0-100)
#define MOTOR_KICK_MS    100  // kick-start burst duration in milliseconds

// ==================== Globals ====================
httpd_handle_t control_httpd = NULL;
httpd_handle_t stream_httpd = NULL;
DNSServer dnsServer;
unsigned long lastCmdTime = 0;
bool motorsRunning = false;
bool laserOn = false;

// Eye tracking state (updated by control handler, consumed by loop)
volatile int joyTurnVal = 0;    // -255 to 255 (joystick X)
volatile int joyTiltPct = 50;   // 0 to 100 (joystick Y: 0=up, 50=center, 100=down)
EyeDirection currentEyeDir = EYE_CENTER;
bool bootAnimDone = false;      // don't track eyes until boot animation finishes

// ==================== Servo Slew State ====================
volatile int   servoTargetPct   = 50;    // written by callers; slew task reads this
volatile float servoCurrentPctF = 50.0f; // owned exclusively by servoSlewTask

// ==================== Motor Ramp State ====================
volatile int   motorTargetDrive   = 0;   // written by HTTP handler; ramp task reads
volatile int   motorTargetTurn    = 0;
volatile float motorCurrentDriveF = 0.0f; // owned exclusively by motorRampTask
volatile float motorCurrentTurnF  = 0.0f;

// Expression mode state machine
enum ExprMode {
  EXPR_JOYSTICK,   // eyes follow joystick (RC mode)
  EXPR_IDLE,       // bliss expression (no activity for 10s)
  EXPR_HEART,      // heart expression (button pressed, 4s then → bliss)
  EXPR_AI          // AI mode: expression driven by aiState
};
ExprMode exprMode = EXPR_JOYSTICK;
unsigned long lastJoystickActivity = 0;  // millis of last joystick movement
unsigned long heartStartTime = 0;        // millis when heart was triggered
volatile bool heartRequested = false;    // set by HTTP handler, consumed by loop
#define IDLE_TIMEOUT_MS    10000  // 10 seconds to idle → bliss
#define HEART_DURATION_MS  4000   // heart shows for 4 seconds

// ==================== AI Mode ====================
enum AIState { AI_IDLE, AI_RECORDING, AI_PROCESSING, AI_SPEAKING };
volatile AIState aiState = AI_IDLE;
volatile bool aiModeActive = false;     // when true, sound engine yields I2S
String lastAIResponse = "";            // last AI text response (shown in UI)
String lastUserText = "";              // last user transcription

// --- AI-Default / Snap Detection ---
volatile bool snapDetectionEnabled = true;   // snap task runs when true
volatile bool rcModeActive = false;          // true when user is in RC mode
TaskHandle_t snapTaskHandle = NULL;          // handle for snap detection task
volatile AIState lastDrawnAIState = AI_IDLE; // track which AI expression was last drawn
volatile int16_t snapThreshold = 15000;      // configurable snap detection threshold (5000-30000)
volatile unsigned long lastRCHeartbeat = 0;  // last time RC page sent a ping
int aiAnimFrame = 0;                         // current blink animation frame index
unsigned long aiAnimLastMs = 0;              // timestamp of last blink frame switch
unsigned long aiNodStartMs = 0;              // nod cycle reference timestamp
#define RC_HEARTBEAT_TIMEOUT 10000           // 10 seconds without ping → auto-switch to AI

#define MIC_DATA_PIN   41   // GPIO41 - PDM mic data
#define MIC_CLOCK_PIN  42   // GPIO42 - PDM mic clock
#define MIC_SAMPLE_RATE 16000
#define AI_MAX_RECORD_SEC 10  // max recording time

// ==================== URL Decode ====================

void urlDecode(char* str) {
  char* dst = str;
  while (*str) {
    if (*str == '%' && str[1] && str[2]) {
      char hi = str[1], lo = str[2];
      if (isxdigit(hi) && isxdigit(lo)) {
        hi = hi <= '9' ? hi - '0' : (hi & 0x5F) - 'A' + 10;
        lo = lo <= '9' ? lo - '0' : (lo & 0x5F) - 'A' + 10;
        *dst++ = (hi << 4) | lo;
        str += 3;
        continue;
      }
    }
    if (*str == '+') { *dst++ = ' '; str++; }
    else *dst++ = *str++;
  }
  *dst = '\0';
}

// ==================== WiFi NVS Functions ====================

void loadSavedNetworks() {
  wifiPrefs.begin("wifi", true);  // read-only
  savedNetworkCount = wifiPrefs.getInt("count", 0);
  if (savedNetworkCount > MAX_WIFI_NETWORKS) savedNetworkCount = MAX_WIFI_NETWORKS;
  for (int i = 0; i < savedNetworkCount; i++) {
    char keyS[8], keyP[8];
    snprintf(keyS, sizeof(keyS), "ssid%d", i);
    snprintf(keyP, sizeof(keyP), "pass%d", i);
    String s = wifiPrefs.getString(keyS, "");
    String p = wifiPrefs.getString(keyP, "");
    strncpy(savedNetworks[i].ssid, s.c_str(), 32);
    savedNetworks[i].ssid[32] = '\0';
    strncpy(savedNetworks[i].pass, p.c_str(), 64);
    savedNetworks[i].pass[64] = '\0';
  }
  wifiPrefs.end();
  Serial.printf("[WiFi] Loaded %d saved networks from NVS\n", savedNetworkCount);

  // Clean up any corrupted entries with literal %XX from old URL encoding bug
  bool cleaned = false;
  for (int i = savedNetworkCount - 1; i >= 0; i--) {
    if (strchr(savedNetworks[i].ssid, '%') != NULL) {
      Serial.printf("[WiFi] Removing corrupted SSID: %s\n", savedNetworks[i].ssid);
      for (int j = i; j < savedNetworkCount - 1; j++) {
        memcpy(&savedNetworks[j], &savedNetworks[j + 1], sizeof(WifiNetwork));
      }
      savedNetworkCount--;
      cleaned = true;
    }
  }
  if (cleaned) saveNetworksToNVS();
}

void saveNetworksToNVS() {
  wifiPrefs.begin("wifi", false);  // read-write
  wifiPrefs.putInt("count", savedNetworkCount);
  for (int i = 0; i < savedNetworkCount; i++) {
    char keyS[8], keyP[8];
    snprintf(keyS, sizeof(keyS), "ssid%d", i);
    snprintf(keyP, sizeof(keyP), "pass%d", i);
    wifiPrefs.putString(keyS, savedNetworks[i].ssid);
    wifiPrefs.putString(keyP, savedNetworks[i].pass);
  }
  // Clean up orphaned keys
  for (int i = savedNetworkCount; i < MAX_WIFI_NETWORKS; i++) {
    char keyS[8], keyP[8];
    snprintf(keyS, sizeof(keyS), "ssid%d", i);
    snprintf(keyP, sizeof(keyP), "pass%d", i);
    wifiPrefs.remove(keyS);
    wifiPrefs.remove(keyP);
  }
  wifiPrefs.end();
}

bool addSavedNetwork(const char* ssid, const char* pass) {
  // Update password if SSID already exists
  for (int i = 0; i < savedNetworkCount; i++) {
    if (strcmp(savedNetworks[i].ssid, ssid) == 0) {
      strncpy(savedNetworks[i].pass, pass, 64);
      savedNetworks[i].pass[64] = '\0';
      saveNetworksToNVS();
      Serial.printf("[WiFi] Updated password for: %s\n", ssid);
      return true;
    }
  }
  if (savedNetworkCount >= MAX_WIFI_NETWORKS) {
    Serial.println("[WiFi] Max networks reached");
    return false;
  }
  strncpy(savedNetworks[savedNetworkCount].ssid, ssid, 32);
  savedNetworks[savedNetworkCount].ssid[32] = '\0';
  strncpy(savedNetworks[savedNetworkCount].pass, pass, 64);
  savedNetworks[savedNetworkCount].pass[64] = '\0';
  savedNetworkCount++;
  saveNetworksToNVS();
  Serial.printf("[WiFi] Saved network: %s (total: %d)\n", ssid, savedNetworkCount);
  return true;
}

bool deleteSavedNetwork(int idx) {
  if (idx < 0 || idx >= savedNetworkCount) return false;
  Serial.printf("[WiFi] Deleting network: %s\n", savedNetworks[idx].ssid);
  for (int i = idx; i < savedNetworkCount - 1; i++) {
    memcpy(&savedNetworks[i], &savedNetworks[i + 1], sizeof(WifiNetwork));
  }
  savedNetworkCount--;
  if (connectedNetworkIdx == idx) connectedNetworkIdx = -1;
  else if (connectedNetworkIdx > idx) connectedNetworkIdx--;
  saveNetworksToNVS();
  return true;
}

bool connectToSavedNetwork(int idx) {
  if (idx < 0 || idx >= savedNetworkCount) return false;
  Serial.printf("[WiFi] Connecting to: %s\n", savedNetworks[idx].ssid);
  WiFi.disconnect(false);  // disconnect STA only, keep AP
  delay(100);
  WiFi.begin(savedNetworks[idx].ssid, savedNetworks[idx].pass);
  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 5000) {
    delay(500);
    Serial.print(".");
  }
  Serial.println();
  if (WiFi.status() == WL_CONNECTED) {
    wifiSTAConnected = true;
    connectedNetworkIdx = idx;
    Serial.printf("[WiFi] Connected! IP: %s\n", WiFi.localIP().toString().c_str());
    return true;
  }
  Serial.println("[WiFi] Connection failed");
  return false;
}

bool connectToAnySavedNetwork() {
  for (int i = 0; i < savedNetworkCount; i++) {
    Serial.printf("[WiFi] Trying network %d: %s\n", i, savedNetworks[i].ssid);
    if (connectToSavedNetwork(i)) return true;
  }
  return false;
}

// ==================== Motor Functions ====================

// Track whether each motor was stopped (for kick-start detection)
bool motorA_wasStopped = true;
bool motorB_wasStopped = true;

// ==================== Motor Ramp Task ====================
// Runs at 50 Hz. Steps currentDrive/currentTurn toward their targets at
// MOTOR_RAMP_RATE PWM units per tick, then calls setMotors with skipKick=true.
// Direct calls (boot animation, watchdog) bypass this task via setMotors/motorsStop.
void setMotors(int drive, int turn, bool skipKick);  // forward declaration
#define MOTOR_RAMP_RATE 15.0f   // PWM units per 20ms tick (0→255 in ~340ms)

void motorRampTask(void* param) {
  const TickType_t INTERVAL = pdMS_TO_TICKS(20);
  TickType_t lastWake = xTaskGetTickCount();

  while (true) {
    vTaskDelayUntil(&lastWake, INTERVAL);

    // Don't interfere with boot animation direct motor calls
    if (!bootAnimDone) continue;

    float tD = (float)motorTargetDrive;
    float tT = (float)motorTargetTurn;

    // Ramp drive
    float dD = tD - motorCurrentDriveF;
    motorCurrentDriveF += constrain(dD, -MOTOR_RAMP_RATE, MOTOR_RAMP_RATE);
    if (fabsf(motorCurrentDriveF - tD) < 0.5f) motorCurrentDriveF = tD;

    // Ramp turn
    float dT = tT - motorCurrentTurnF;
    motorCurrentTurnF += constrain(dT, -MOTOR_RAMP_RATE, MOTOR_RAMP_RATE);
    if (fabsf(motorCurrentTurnF - tT) < 0.5f) motorCurrentTurnF = tT;

    // skipKick=true: dead-zone (40% min PWM) handles stiction; no kick jolt mid-ramp
    setMotors((int)motorCurrentDriveF, (int)motorCurrentTurnF, true);
  }
}

void motorsInit() {
  ledcAttach(MOTOR_A_FWD, MOTOR_PWM_FREQ, MOTOR_PWM_RES);
  ledcAttach(MOTOR_A_REV, MOTOR_PWM_FREQ, MOTOR_PWM_RES);
  ledcAttach(MOTOR_B_FWD, MOTOR_PWM_FREQ, MOTOR_PWM_RES);
  ledcAttach(MOTOR_B_REV, MOTOR_PWM_FREQ, MOTOR_PWM_RES);
  motorsStop();
  xTaskCreate(motorRampTask, "motorRamp", 1536, NULL, 2, NULL);
}

void motorsStop() {
  ledcWrite(MOTOR_A_FWD, 0);
  ledcWrite(MOTOR_A_REV, 0);
  ledcWrite(MOTOR_B_FWD, 0);
  ledcWrite(MOTOR_B_REV, 0);
  // Reset ramp state so the task doesn't restart motion after a hard stop
  motorTargetDrive   = 0;
  motorTargetTurn    = 0;
  motorCurrentDriveF = 0.0f;
  motorCurrentTurnF  = 0.0f;
  motorsRunning = false;
  motorA_wasStopped = true;
  motorB_wasStopped = true;
  motorLeftSpeed = 0;
  motorRightSpeed = 0;
}

// Apply dead zone: remap 1-255 → minPWM-255 so motors always have enough
// torque to overcome static friction. 0 stays 0 (full stop).
int applyMotorDeadZone(int absSpeed) {
  if (absSpeed <= 0) return 0;
  int minPWM = (MOTOR_MIN_PCT * 255) / 100;  // 30% → 77
  return map(absSpeed, 1, 255, minPWM, 255);
}

// Kick-start: brief high-power burst to break static friction,
// then immediately drop to requested speed.
void kickStartMotor(int fwdPin, int revPin, int speed) {
  int kickPWM = (MOTOR_KICK_PCT * 255) / 100;  // 80% → 204
  if (speed > 0) {
    ledcWrite(fwdPin, kickPWM);
    ledcWrite(revPin, 0);
  } else {
    ledcWrite(fwdPin, 0);
    ledcWrite(revPin, kickPWM);
  }
  delay(MOTOR_KICK_MS);  // brief burst
}

void setMotor(int fwdPin, int revPin, int speed, bool &wasStopped, bool skipKick = false) {
  // speed: -255 to 255
  if (speed != 0) {
    // Kick-start on transition from stopped → moving (skipped when called from ramp task)
    if (wasStopped && !skipKick) {
      kickStartMotor(fwdPin, revPin, speed);
    }
    wasStopped = false;
    if (speed > 0) {
      ledcWrite(fwdPin, applyMotorDeadZone(speed));
      ledcWrite(revPin, 0);
    } else {
      ledcWrite(fwdPin, 0);
      ledcWrite(revPin, applyMotorDeadZone(-speed));
    }
  } else {
    ledcWrite(fwdPin, 0);
    ledcWrite(revPin, 0);
    wasStopped = true;
  }
}

void setMotors(int drive, int turn, bool skipKick = false) {
  // Mix drive + turn into differential left/right
  int left  = constrain(drive + turn, -255, 255);
  int right = constrain(drive - turn, -255, 255);
  motorLeftSpeed  = left;   // update volatile globals for sound engine
  motorRightSpeed = right;
  setMotor(MOTOR_A_FWD, MOTOR_A_REV, left,  motorA_wasStopped, skipKick);
  setMotor(MOTOR_B_FWD, MOTOR_B_REV, right, motorB_wasStopped, skipKick);
  motorsRunning = (drive != 0 || turn != 0);
}

// ==================== Servo Slew Task ====================
// Runs at ~67 Hz. Moves servoCurrentPctF toward servoTargetPct using an
// exponential ease-out (25% of remaining per tick, capped at 5%/tick).
// This is the ONLY place that writes to the servo LEDC channel.
#define SERVO_SLEW_ALPHA    0.25f  // ease-out factor (fraction of distance per tick)
#define SERVO_SLEW_MAX_STEP 5.0f  // max % per tick — prevents slamming on large jumps
#define SERVO_SLEW_DEADBAND 0.05f // stop moving when closer than this (avoids jitter)

void servoSlewTask(void* param) {
  const TickType_t INTERVAL = pdMS_TO_TICKS(15);
  TickType_t lastWake = xTaskGetTickCount();

  while (true) {
    vTaskDelayUntil(&lastWake, INTERVAL);

    float target = (float)servoTargetPct;
    float dist   = target - servoCurrentPctF;

    if (fabsf(dist) < SERVO_SLEW_DEADBAND) {
      servoCurrentPctF = target;  // snap to avoid endless micro-updates
      continue;
    }

    float step = dist * SERVO_SLEW_ALPHA;
    // Cap velocity so large jumps don't slam the servo
    if (step >  SERVO_SLEW_MAX_STEP) step =  SERVO_SLEW_MAX_STEP;
    if (step < -SERVO_SLEW_MAX_STEP) step = -SERVO_SLEW_MAX_STEP;

    servoCurrentPctF += step;

    // Convert float percent to microseconds and write
    int pulseUs = SERVO_MIN_US + (int)(servoCurrentPctF * (float)(SERVO_MAX_US - SERVO_MIN_US) / 100.0f);
    servoSetPulseUs(pulseUs);
  }
}

// ==================== Servo Functions (Arduino LEDC) ====================

void servoInit() {
  ledcAttach(SERVO_PIN, SERVO_FREQ, SERVO_RES);
  servoCurrentPctF = 50.0f;
  servoTargetPct   = 50;
  servoSetPulseUs(SERVO_CENTER_US);
  xTaskCreate(servoSlewTask, "servoSlew", 1536, NULL, 2, NULL);
  Serial.printf("[OK] Servo attached on GPIO%d (50Hz, %d-bit)\n", SERVO_PIN, SERVO_RES);
}

void servoSetPulseUs(int pulseUs) {
  pulseUs = constrain(pulseUs, SERVO_MIN_US, SERVO_MAX_US);
  // 50Hz → 20000us period. With 14-bit res → 16384 steps
  // duty = pulseUs * 16384 / 20000
  uint32_t duty = (uint32_t)((float)pulseUs * 16384.0f / 20000.0f);
  ledcWrite(SERVO_PIN, duty);
}

void servoSetPercent(int pct) {
  // Sets the slew target; servoSlewTask applies the S-curve and writes LEDC
  servoTargetPct = constrain(pct, 0, 100);
}

// ==================== Temperature Sensor ====================

void tempSensorInit() {
  Wire.begin(I2C_SDA, I2C_SCL);
  if (tempSensor.begin() == 0) {
    tempSensor.enterSleepMode(false);
    delay(200);
    tempSensorOk = true;
    Serial.println("[OK] MLX90614 temperature sensor found");
  } else {
    Serial.println("[WARN] MLX90614 not found — temp will show N/A");
  }
}

void tempSensorRead() {
  if (!tempSensorOk) return;
  lastAmbientC = tempSensor.getAmbientTempCelsius();
  lastObjectC = tempSensor.getObjectTempCelsius();
}

// ==================== Distance Sensor ====================

void distSensorInit() {
  // First check if VL53L0X is actually present on I2C bus at default address 0x29
  Wire.beginTransmission(0x29);
  uint8_t i2cErr = Wire.endTransmission();
  if (i2cErr != 0) {
    Serial.printf("[WARN] VL53L0X not found at 0x29 (I2C error: %d) — distance will show N/A\n", i2cErr);
    distSensorOk = false;
    return;
  }
  Serial.println("[OK] VL53L0X detected at 0x29");

  // begin(0x30) reprograms VL53L0X from default 0x29 to 0x30
  // MUST NOT use 0x50 — that conflicts with IS31FL3733 IC1 (left display)
  distSensor.begin(0x30);
  distSensor.setMode(distSensor.eContinuous, distSensor.eHigh);
  distSensor.start();
  distSensorOk = true;
  Serial.println("[OK] VL53L0X distance sensor initialized (reprogrammed to 0x30)");
}

void distSensorRead() {
  if (!distSensorOk) return;
  int raw = distSensor.getDistance();
  // Log raw value for debugging (0 and 8190 are typical error values)
  static unsigned long lastDistLog = 0;
  if (millis() - lastDistLog > 2000) {
    lastDistLog = millis();
    Serial.printf("[Dist] raw=%d mm\n", raw);
  }
  // VL53L0X returns 0 on error/timeout and 8190 on out-of-range
  if (raw > 0 && raw < 8190) {
    lastDistMM = raw;
  } else {
    lastDistMM = -1;  // indicate error
  }
}

// ==================== Laser Functions ====================

void laserInit() {
  pinMode(LASER_PIN, OUTPUT);
  digitalWrite(LASER_PIN, HIGH);   // Active-low: HIGH = laser OFF at boot
  laserOn = false;
  Serial.println("[OK] Laser on GPIO9 (active-low)");
}

// ==================== Speaker / Horn ====================

void speakerInit() {
  speaker.setPins(I2S_BCLK, I2S_LRC, I2S_DOUT);
  if (speaker.begin(I2S_MODE_STD, HORN_SAMPLE_RATE, I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO)) {
    speakerOk = true;
    Serial.println("[OK] Speaker I2S initialized");
  } else {
    Serial.println("[WARN] Speaker init failed");
  }
}

void hornTask(void* param) {
  // Cute ascending chirp: C5 → E5 → G5 (major triad)
  const float notes[] = {523.25f, 659.25f, 783.99f};
  const int durMs[] = {80, 80, 120};
  const int gapMs = 30;
  const int bufSize = 256;
  int16_t buf[bufSize];

  for (int n = 0; n < 3; n++) {
    int totalSamples = HORN_SAMPLE_RATE * durMs[n] / 1000;
    int fadeLen = totalSamples / 4;
    if (fadeLen > 80) fadeLen = 80;
    int written = 0;

    while (written < totalSamples) {
      int chunk = totalSamples - written;
      if (chunk > bufSize) chunk = bufSize;
      for (int i = 0; i < chunk; i++) {
        int pos = written + i;
        float t = (float)pos / HORN_SAMPLE_RATE;
        float env = 1.0f;
        if (pos < fadeLen) env = (float)pos / fadeLen;
        if (pos > totalSamples - fadeLen) env = (float)(totalSamples - pos) / fadeLen;
        buf[i] = (int16_t)(sinf(2.0f * M_PI * notes[n] * t) * 6000.0f * env);
      }
      speaker.write((uint8_t*)buf, chunk * sizeof(int16_t));
      written += chunk;
    }

    // Gap between notes
    if (n < 2) {
      int gapSamples = HORN_SAMPLE_RATE * gapMs / 1000;
      memset(buf, 0, bufSize * sizeof(int16_t));
      int gw = 0;
      while (gw < gapSamples) {
        int chunk = gapSamples - gw;
        if (chunk > bufSize) chunk = bufSize;
        speaker.write((uint8_t*)buf, chunk * sizeof(int16_t));
        gw += chunk;
      }
    }
  }

  // Flush silence to prevent MAX98357 auto-mute click
  memset(buf, 0, bufSize * sizeof(int16_t));
  speaker.write((uint8_t*)buf, bufSize * sizeof(int16_t));

  hornPlaying = false;
  vTaskDelete(NULL);
}

void playHorn() {
  if (hornPlaying || !speakerOk) return;
  hornPlaying = true;
  xTaskCreate(hornTask, "horn", 4096, NULL, 1, NULL);
}

// ==================== Wake-Up Yawn Sound ====================

// Interpolate linearly between two values based on position within a range
static inline float yawnLerp(float t, float a, float b) { return a + (b - a) * t; }

void yawnSoundTask(void* param) {
  hornPlaying = true;  // tell FM synth sound engine to yield

  const int SR = 16000;
  const int BUF = 256;
  int16_t buf[BUF];
  float phase = 0.0f, modPhase = 0.0f;
  const float modRatio = 1.5f;
  const int totalSamples = (int)(SR * 4.0f);  // 4.0 seconds

  // Phase boundaries in samples (stretched to 4s)
  const int pStart = 0;                    // 0.0s
  const int pRise  = (int)(SR * 0.6f);     // 0.6s  (breathy start)
  const int pPeak  = (int)(SR * 2.0f);     // 2.0s  (long rising yawn)
  const int pFall  = (int)(SR * 2.5f);     // 2.5s  (hold at peak)
  const int pSigh  = (int)(SR * 3.3f);     // 3.3s  (relaxing descent)
  // 3.3–4.0s = sigh/fade out

  for (int s = 0; s < totalSamples; s += BUF) {
    int chunk = totalSamples - s;
    if (chunk > BUF) chunk = BUF;

    for (int i = 0; i < chunk; i++) {
      int pos = s + i;
      float freq, modIdx, amp;

      if (pos < pRise) {
        // Phase 1: Start — quiet breathy awakening
        float t = (float)(pos - pStart) / (pRise - pStart);
        freq   = yawnLerp(t, 80.0f, 120.0f);
        modIdx = 0.2f;
        amp    = yawnLerp(t, 0.0f, 3000.0f);
      } else if (pos < pPeak) {
        // Phase 2: Rise — yawn opening up
        float t = (float)(pos - pRise) / (pPeak - pRise);
        freq   = yawnLerp(t, 120.0f, 350.0f);
        modIdx = yawnLerp(t, 0.2f, 1.5f);
        amp    = yawnLerp(t, 3000.0f, 4500.0f);
      } else if (pos < pFall) {
        // Phase 3: Peak — hold at top of yawn
        freq   = 350.0f;
        modIdx = 1.5f;
        amp    = 4500.0f;
      } else if (pos < pSigh) {
        // Phase 4: Fall — relaxing descent
        float t = (float)(pos - pFall) / (pSigh - pFall);
        freq   = yawnLerp(t, 350.0f, 100.0f);
        modIdx = yawnLerp(t, 1.5f, 0.3f);
        amp    = yawnLerp(t, 4500.0f, 2000.0f);
      } else {
        // Phase 5: Sigh — gentle fade out
        float t = (float)(pos - pSigh) / (totalSamples - pSigh);
        freq   = yawnLerp(t, 100.0f, 80.0f);
        modIdx = yawnLerp(t, 0.3f, 0.1f);
        amp    = yawnLerp(t, 2000.0f, 0.0f);
      }

      // FM synthesis: carrier + modulator
      float sample = amp * sinf(phase + modIdx * sinf(modPhase));
      buf[i] = (int16_t)sample;

      // Advance phase accumulators (continuous, no reset = click-free)
      float phaseInc = 2.0f * M_PI * freq / (float)SR;
      phase    += phaseInc;
      modPhase += phaseInc * modRatio;

      // Keep phases bounded to avoid float precision loss
      if (phase    > 2.0f * M_PI * 100.0f) phase    -= 2.0f * M_PI * 100.0f;
      if (modPhase > 2.0f * M_PI * 100.0f) modPhase -= 2.0f * M_PI * 100.0f;
    }

    speaker.write((uint8_t*)buf, chunk * sizeof(int16_t));
  }

  // Flush silence to prevent MAX98357 auto-mute click
  memset(buf, 0, BUF * sizeof(int16_t));
  speaker.write((uint8_t*)buf, BUF * sizeof(int16_t));

  hornPlaying = false;
  Serial.println("[Yawn] Sound complete");
  vTaskDelete(NULL);
}

void playYawnSound() {
  if (!speakerOk) return;
  Serial.println("[Yawn] Playing wake-up yawn sound");
  xTaskCreate(yawnSoundTask, "yawn", 4096, NULL, 1, NULL);
}

// ==================== Wiggle Sound Effect ====================

void wiggleSoundTask(void* param) {
  hornPlaying = true;  // suppress FM synth motor sound during wiggle

  const int SR = 16000;
  const int BUF = 256;
  int16_t buf[BUF];
  float phase = 0.0f, modPhase = 0.0f;
  const float modRatio = 1.5f;
  const int wiggles = 3;
  const int samplesPerWiggle = SR * 250 / 1000;  // 250ms each
  const int totalSamples = samplesPerWiggle * wiggles;

  for (int s = 0; s < totalSamples; s += BUF) {
    int chunk = totalSamples - s;
    if (chunk > BUF) chunk = BUF;

    for (int i = 0; i < chunk; i++) {
      int pos = s + i;
      int wiggleIdx = pos / samplesPerWiggle;          // which wiggle (0-7)
      float posInWiggle = (float)(pos % samplesPerWiggle) / samplesPerWiggle;  // 0..1

      // Alternating pitch swoops: even = rise, odd = fall
      float freqLow = 150.0f, freqHigh = 320.0f;
      float freq;
      if (wiggleIdx % 2 == 0) {
        freq = yawnLerp(posInWiggle, freqLow, freqHigh);   // swoop up
      } else {
        freq = yawnLerp(posInWiggle, freqHigh, freqLow);   // swoop down
      }

      // Bouncy amplitude envelope per wiggle: quick attack, sustain, soft decay
      float amp;
      if (posInWiggle < 0.08f) {
        amp = yawnLerp(posInWiggle / 0.08f, 0.0f, 3500.0f);   // 8% attack
      } else if (posInWiggle < 0.75f) {
        amp = 3500.0f;                                          // sustain
      } else {
        amp = yawnLerp((posInWiggle - 0.75f) / 0.25f, 3500.0f, 500.0f);  // decay (not to zero — keeps continuity)
      }

      // Playful modulation: moderate index for bouncy character
      float modIdx = 0.8f + 0.4f * sinf(2.0f * M_PI * 4.0f * posInWiggle);  // subtle wobble within each wiggle

      float sample = amp * sinf(phase + modIdx * sinf(modPhase));
      buf[i] = (int16_t)sample;

      float phaseInc = 2.0f * M_PI * freq / (float)SR;
      phase    += phaseInc;
      modPhase += phaseInc * modRatio;

      if (phase    > 2.0f * M_PI * 100.0f) phase    -= 2.0f * M_PI * 100.0f;
      if (modPhase > 2.0f * M_PI * 100.0f) modPhase -= 2.0f * M_PI * 100.0f;
    }

    speaker.write((uint8_t*)buf, chunk * sizeof(int16_t));
  }

  // Flush silence
  memset(buf, 0, BUF * sizeof(int16_t));
  speaker.write((uint8_t*)buf, BUF * sizeof(int16_t));

  hornPlaying = false;
  Serial.println("[Wiggle] Sound complete");
  vTaskDelete(NULL);
}

void playWiggleSound() {
  if (!speakerOk) return;
  Serial.println("[Wiggle] Playing wiggle sound");
  xTaskCreate(wiggleSoundTask, "wiggle", 4096, NULL, 1, NULL);
}

// ==================== Snap Detection ====================

// Short ascending chirp to acknowledge double-snap (~200ms)
void playSnapAckSound() {
  speaker.setPins(I2S_BCLK, I2S_LRC, I2S_DOUT);
  if (!speaker.begin(I2S_MODE_STD, HORN_SAMPLE_RATE, I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO)) {
    Serial.println("[Snap] Speaker init failed for ack beep");
    return;
  }

  const int BUF = 256;
  int16_t buf[BUF];
  float phase = 0.0f;

  // Two ascending tones: 800Hz 80ms + 1200Hz 80ms
  float freqs[] = {800.0f, 1200.0f};
  int durSamples[] = {1280, 1280};  // 80ms each at 16kHz

  for (int t = 0; t < 2; t++) {
    int written = 0;
    while (written < durSamples[t]) {
      int chunk = min(BUF, durSamples[t] - written);
      for (int i = 0; i < chunk; i++) {
        int pos = written + i;
        float env = 1.0f;
        int fadeLen = 200;  // ~12ms fade in/out
        if (pos < fadeLen) env = (float)pos / fadeLen;
        if (pos > durSamples[t] - fadeLen) env = (float)(durSamples[t] - pos) / fadeLen;
        buf[i] = (int16_t)(sinf(phase) * 5000.0f * env);
        phase += 2.0f * M_PI * freqs[t] / HORN_SAMPLE_RATE;
        if (phase >= 2.0f * M_PI) phase -= 2.0f * M_PI;
      }
      speaker.write((uint8_t*)buf, chunk * sizeof(int16_t));
      written += chunk;
    }
  }

  // Flush silence to prevent MAX98357 auto-mute click
  memset(buf, 0, sizeof(buf));
  speaker.write((uint8_t*)buf, sizeof(buf));

  speaker.end();
  delay(50);
  Serial.println("[Snap] Ack beep played");
}

// Forward declare aiStartRecording (defined later)
void aiStartRecording();

// Background task: listens for double-snap to trigger AI conversation
void snapDetectionTask(void* param) {
  Serial.println("[Snap] Detection task started");

  const int CHUNK_SAMPLES = 64;
  int16_t samples[CHUNK_SAMPLES];

  const unsigned long DOUBLE_SNAP_WINDOW = 800;
  const unsigned long SNAP_MIN_GAP = 100;

  while (true) {
    // Gate: only listen when conditions are met
    if (!snapDetectionEnabled || rcModeActive || aiState != AI_IDLE) {
      vTaskDelay(pdMS_TO_TICKS(200));
      continue;
    }

    // Init PDM mic
    I2SClass snapMic;
    snapMic.setPinsPdmRx(MIC_CLOCK_PIN, MIC_DATA_PIN);
    if (!snapMic.begin(I2S_MODE_PDM_RX, MIC_SAMPLE_RATE, I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO)) {
      Serial.println("[Snap] Mic init failed, retrying...");
      vTaskDelay(pdMS_TO_TICKS(2000));
      continue;
    }
    Serial.println("[Snap] Listening for snaps...");

    // Discard warmup noise (300ms)
    unsigned long warmupEnd = millis() + 300;
    while (millis() < warmupEnd) {
      if (snapMic.available() > 0) {
        snapMic.readBytes((char*)samples, min((size_t)snapMic.available(), sizeof(samples)));
      }
      vTaskDelay(pdMS_TO_TICKS(5));
    }

    unsigned long firstSnapTime = 0;
    bool waitingForSecond = false;
    bool triggered = false;

    // Snap detection loop
    while (snapDetectionEnabled && !rcModeActive && aiState == AI_IDLE) {
      size_t avail = snapMic.available();
      if (avail >= CHUNK_SAMPLES * sizeof(int16_t)) {
        size_t toRead = min(avail, (size_t)(CHUNK_SAMPLES * sizeof(int16_t)));
        snapMic.readBytes((char*)samples, toRead);
        int readSamples = toRead / sizeof(int16_t);

        // Find peak amplitude
        int16_t peak = 0;
        for (int i = 0; i < readSamples; i++) {
          int16_t absVal = abs(samples[i]);
          if (absVal > peak) peak = absVal;
        }

        unsigned long now = millis();

        if (peak > snapThreshold) {
          if (!waitingForSecond) {
            firstSnapTime = now;
            waitingForSecond = true;
            Serial.printf("[Snap] First snap (peak=%d)\n", peak);
          } else if (now - firstSnapTime >= SNAP_MIN_GAP) {
            Serial.printf("[Snap] Double-snap confirmed (peak=%d, gap=%lums)\n",
                          peak, now - firstSnapTime);
            triggered = true;
            break;
          }
        }

        // Timeout: reset if second snap doesn't arrive
        if (waitingForSecond && now - firstSnapTime > DOUBLE_SNAP_WINDOW) {
          waitingForSecond = false;
        }
      }

      vTaskDelay(pdMS_TO_TICKS(5));
    }

    // Stop snap mic
    snapMic.end();

    if (triggered) {
      // Play acknowledgment chirp
      playSnapAckSound();

      // Start AI conversation pipeline
      aiStartRecording();

      // Wait for conversation to complete
      while (aiState != AI_IDLE) {
        vTaskDelay(pdMS_TO_TICKS(200));
      }

      // Post-AI cleanup: reclaim I2S for snap mic
      if (!rcModeActive) {
        speaker.end();
        delay(50);
        aiModeActive = true;
      }

      // Cooldown before resuming detection
      vTaskDelay(pdMS_TO_TICKS(500));
    }
  }
}

// ==================== FM Synth Sound Engine ====================

// Logarithmic frequency mapping: speed → carrier frequency
// Most pitch change at low speeds (feels more natural)
float speedToFreq(int absSpeed) {
  if (absSpeed <= 0) return SND_MIN_FREQ;
  float t = (float)absSpeed / 255.0f;
  // Logarithmic: more change at low end
  float logT = logf(1.0f + t * 9.0f) / logf(10.0f);  // 0..1 log-scaled
  return SND_MIN_FREQ + (SND_MAX_FREQ - SND_MIN_FREQ) * logT;
}

// Speed → modulation index (controls harmonic richness)
float speedToModIndex(int absSpeed) {
  float t = (float)absSpeed / 255.0f;
  return SND_MOD_IDX_MIN + (SND_MOD_IDX_MAX - SND_MOD_IDX_MIN) * t;
}

// Speed → amplitude with fade-in at low speeds
float speedToAmplitude(int absSpeed) {
  if (absSpeed <= 0) return 0.0f;
  if (absSpeed <= SND_FADE_IN_SPEED) {
    // Fade in from 0 to a base level
    return (SND_MAX_AMP * 0.33f) * ((float)absSpeed / SND_FADE_IN_SPEED);
  }
  // Linear from 33% to 100% amplitude
  float t = (float)(absSpeed - SND_FADE_IN_SPEED) / (255.0f - SND_FADE_IN_SPEED);
  return SND_MAX_AMP * (0.33f + 0.67f * t);
}

void soundEngineTask(void* param) {
  int16_t buf[SND_BUF_SIZE];
  const float twoPi = 2.0f * M_PI;
  const float samplePeriod = 1.0f / SND_SAMPLE_RATE;

  // Continuous phase accumulators (never reset — prevents clicks)
  float carrierPhase = 0.0f;
  float modPhase = 0.0f;
  float wobblePhase = 0.0f;

  // Smoothed (interpolated) parameters — avoid pops on speed change
  float curFreq = 0.0f;
  float curModIndex = 0.0f;
  float curAmplitude = 0.0f;
  float curModRatio = SND_MOD_RATIO_FWD;

  // Silence counter: how many consecutive silent buffers
  int silentBuffers = 0;
  const int SILENT_THRESHOLD = 20;  // ~320ms of silence before sleeping

  Serial.println("[SoundEngine] Task started");

  while (true) {
    // --- Yield if horn is playing or AI mode owns the speaker ---
    if (hornPlaying || aiModeActive) {
      // Reset phase to avoid pop when resuming
      silentBuffers = SILENT_THRESHOLD;
      vTaskDelay(pdMS_TO_TICKS(50));
      continue;
    }

    // --- Skip if sound disabled ---
    if (!soundEnabled || !speakerOk) {
      silentBuffers = SILENT_THRESHOLD;
      vTaskDelay(pdMS_TO_TICKS(100));
      continue;
    }

    // --- Read motor speeds (volatile) ---
    int leftSpd = motorLeftSpeed;
    int rightSpd = motorRightSpeed;
    int absLeft = abs(leftSpd);
    int absRight = abs(rightSpd);

    // Average speed for base pitch
    int avgSpeed = (absLeft + absRight) / 2;
    // Speed difference for turning wobble
    int speedDiff = abs(absLeft - absRight);
    // Dominant direction (use the motor with higher absolute speed)
    bool isReverse = false;
    if (absLeft >= absRight) {
      isReverse = (leftSpd < 0);
    } else {
      isReverse = (rightSpd < 0);
    }

    // --- Compute target parameters ---
    float targetFreq = speedToFreq(avgSpeed);
    float targetModIndex = speedToModIndex(avgSpeed);
    float targetAmplitude = speedToAmplitude(avgSpeed);
    float targetModRatio = isReverse ? SND_MOD_RATIO_REV : SND_MOD_RATIO_FWD;

    // Add reverse offset: slightly lower pitch in reverse
    if (isReverse && avgSpeed > 0) {
      targetFreq -= 20.0f;
      if (targetFreq < SND_MIN_FREQ) targetFreq = SND_MIN_FREQ;
    }

    // --- Smooth interpolation toward targets ---
    curFreq      += (targetFreq - curFreq) * SND_SMOOTH_FACTOR;
    curModIndex  += (targetModIndex - curModIndex) * SND_SMOOTH_FACTOR;
    curAmplitude += (targetAmplitude - curAmplitude) * SND_SMOOTH_FACTOR;
    curModRatio  += (targetModRatio - curModRatio) * SND_SMOOTH_FACTOR;

    // --- Check if effectively silent ---
    if (curAmplitude < 10.0f && targetAmplitude < 1.0f) {
      silentBuffers++;
      if (silentBuffers > SILENT_THRESHOLD) {
        // Sleep to save CPU — will be woken by motor commands
        vTaskDelay(pdMS_TO_TICKS(50));
        continue;
      }
    } else {
      silentBuffers = 0;
    }

    // --- Compute turning wobble amount ---
    float wobbleAmt = 0.0f;
    if (speedDiff > 20 && avgSpeed > 10) {
      wobbleAmt = SND_WOBBLE_DEPTH * ((float)speedDiff / 255.0f);
    }

    // --- Generate FM synthesis buffer ---
    for (int i = 0; i < SND_BUF_SIZE; i++) {
      // Turning wobble: subtle frequency variation
      float wobbleOffset = 0.0f;
      if (wobbleAmt > 0.01f) {
        wobbleOffset = wobbleAmt * sinf(wobblePhase);
        wobblePhase += twoPi * SND_WOBBLE_HZ * samplePeriod;
        if (wobblePhase >= twoPi) wobblePhase -= twoPi;
      }

      float freq = curFreq + wobbleOffset;
      float modFreq = freq * curModRatio;

      // FM synthesis: output = sin(carrierPhase + modIndex * sin(modPhase))
      float modulator = sinf(modPhase);
      float sample = sinf(carrierPhase + curModIndex * modulator);

      buf[i] = (int16_t)(sample * curAmplitude);

      // Advance phase accumulators
      carrierPhase += twoPi * freq * samplePeriod;
      modPhase += twoPi * modFreq * samplePeriod;

      // Keep phases bounded to avoid floating point precision loss
      if (carrierPhase >= twoPi) carrierPhase -= twoPi;
      if (modPhase >= twoPi) modPhase -= twoPi;
    }

    // --- Write buffer to I2S speaker ---
    speaker.write((uint8_t*)buf, SND_BUF_SIZE * sizeof(int16_t));
  }
}

void startSoundEngine() {
  if (!speakerOk) return;
  if (soundTaskHandle != NULL) return;  // already running
  xTaskCreatePinnedToCore(
    soundEngineTask,
    "fmsynth",
    4096,
    NULL,
    1,                // priority (same as horn)
    &soundTaskHandle,
    0                 // pin to core 0 (core 1 handles WiFi/camera)
  );
  Serial.println("[OK] FM Synth sound engine started on core 0");
}

// ==================== LED Face Display Functions ====================

void displayInit() {
  // Wire.begin() already called in tempSensorInit()
  face.init(128);  // 50% brightness
  displayOk = true;
  Serial.println("[OK] LED face display initialized (IC1=0x50, IC2=0x5F)");
}

// Draw a full-RGB frame from PROGMEM data onto the 16x8 display
// Frame format: row-major, index = (y * 16 + x) * 3 → R, G, B
//
// Coordinate fix: the physical display has x=top-to-bottom, y=left-to-right
// but the expression designer stores x=left-to-right, y=top-to-bottom.
// We swap axes within each 8x8 eye block to correct the 90° rotation.
void drawRGBFrame(const uint8_t *data) {
  face.clear();
  for (uint8_t y = 0; y < 8; y++) {
    for (uint8_t x = 0; x < 16; x++) {
      uint16_t i = ((uint16_t)y * 16 + x) * 3;
      uint8_t r = pgm_read_byte(&data[i]);
      uint8_t g = pgm_read_byte(&data[i + 1]);
      uint8_t b = pgm_read_byte(&data[i + 2]);
      if (r || g || b) {
        // Fix 90° CW rotation: transpose + horizontal flip per eye
        uint8_t eye_offset = (x < 8) ? 0 : 8;
        uint8_t lx = x - eye_offset;
        face.setPixel(eye_offset + y, 7 - lx, r, g, b);
      }
    }
  }
  face.show();
}

// Play an animation sequence (array of ExprFrames)
void playAnimation(const ExprFrame *anim, int frameCount) {
  for (int f = 0; f < frameCount; f++) {
    drawRGBFrame(anim[f].data);
    delay(anim[f].duration_ms);
  }
}

// Boot animation: wakeup → blink → look_left_right
void playBootAnimation() {
  if (!displayOk) return;
  Serial.println("[BOOT] Playing boot animation...");

  Serial.println("  → wakeup");
  playYawnSound();  // FM synth yawn runs concurrently on its own task
  playAnimation(expr_wakeup_anim, EXPR_WAKEUP_FRAME_COUNT);

  Serial.println("  → blink");
  playAnimation(expr_blink_anim, EXPR_BLINK_FRAME_COUNT);

  // Start head tilt as concurrent task (runs during look_left_right + wiggle)
  Serial.println("  → head tilt (smooth, concurrent)");
  xTaskCreate([](void* param) {
    const int stepDelay = 20;  // 50Hz update rate for smooth motion

    // Phase 1: Center(50) → Down(80) over 1.2s
    int steps1 = 1200 / stepDelay;
    for (int i = 0; i <= steps1; i++) {
      int pct = 50 + (int)((float)i / steps1 * 30);
      servoSetPercent(pct);
      vTaskDelay(pdMS_TO_TICKS(stepDelay));
    }

    // Phase 2: Down(80) → Up(15) over 1.6s
    int steps2 = 1600 / stepDelay;
    for (int i = 0; i <= steps2; i++) {
      int pct = 80 - (int)((float)i / steps2 * 65);
      servoSetPercent(pct);
      vTaskDelay(pdMS_TO_TICKS(stepDelay));
    }

    // Phase 3: Up(15) → Center(50) over 1.2s
    int steps3 = 1200 / stepDelay;
    for (int i = 0; i <= steps3; i++) {
      int pct = 15 + (int)((float)i / steps3 * 35);
      servoSetPercent(pct);
      vTaskDelay(pdMS_TO_TICKS(stepDelay));
    }

    Serial.println("[Boot] Head tilt complete");
    vTaskDelete(NULL);
  }, "headtilt", 2048, NULL, 1, NULL);

  Serial.println("  → look_left_right");
  playAnimation(expr_look_lr_anim, EXPR_LOOK_LR_FRAME_COUNT);

  // Wheel wiggle: alternate turning left/right for 2 seconds
  Serial.println("  → wheel wiggle");
  playWiggleSound();  // alternating pitch swoops synced to wiggles (suppresses motor sound)
  for (int i = 0; i < 3; i++) {
    int turnDir = (i % 2 == 0) ? 100 : -100;
    setMotors(0, turnDir);
    delay(250);
  }
  motorsStop();

  Serial.println("[BOOT] Animation complete!");
  bootAnimDone = true;
}

// ==================== Expression State Machine ====================

#define EYE_TURN_THRESHOLD  80   // out of 255 — dead zone for left/right

// Get joystick direction from current values
EyeDirection getJoystickDirection() {
  int turn = joyTurnVal;
  int tiltOff = joyTiltPct - 50;
  int tiltScaled = tiltOff * 5;  // scale to match turn range
  int absT = abs(turn);
  int absS = abs(tiltScaled);

  if (absT > EYE_TURN_THRESHOLD || absS > EYE_TURN_THRESHOLD) {
    if (absT >= absS) {
      return (turn < 0) ? EYE_LEFT : EYE_RIGHT;
    } else {
      return (tiltOff < 0) ? EYE_UP : EYE_DOWN;
    }
  }
  return EYE_CENTER;
}

// Returns true if joystick is actively being moved (not centered)
bool isJoystickActive() {
  int turn = joyTurnVal;
  int tiltOff = joyTiltPct - 50;
  int tiltScaled = tiltOff * 5;
  return (abs(turn) > EYE_TURN_THRESHOLD || abs(tiltScaled) > EYE_TURN_THRESHOLD);
}

void updateExpressionState() {
  if (!displayOk || !bootAnimDone) return;

  unsigned long now = millis();

  // --- AI mode expressions (highest priority when in AI mode) ---
  if (exprMode == EXPR_AI) {
    AIState currentAI = aiState;

    // Handle state transitions — set up initial expression + servo
    if (currentAI != lastDrawnAIState) {
      lastDrawnAIState = currentAI;
      switch (currentAI) {
        case AI_IDLE:
          drawRGBFrame(expr_joy_bliss);
          servoSetPercent(50);  // center
          Serial.println("[Expr] AI -> IDLE (bliss)");
          break;
        case AI_RECORDING:
          aiAnimFrame = 0;
          aiAnimLastMs = now;
          drawRGBFrame(expr_blink_anim[0].data);  // start blink loop
          servoSetPercent(50);
          Serial.println("[Expr] AI -> RECORDING (blink loop)");
          break;
        case AI_PROCESSING:
          drawRGBFrame(expr_joy_up);  // eyes look up = thinking
          servoSetPercent(50);
          Serial.println("[Expr] AI -> PROCESSING (eyes up)");
          break;
        case AI_SPEAKING:
          drawRGBFrame(expr_joy_bliss);  // happy face while nodding
          aiNodStartMs = now;
          Serial.println("[Expr] AI -> SPEAKING (nod)");
          break;
      }
    }

    // Continuous blink animation during listening
    if (currentAI == AI_RECORDING) {
      if (now - aiAnimLastMs >= expr_blink_anim[aiAnimFrame].duration_ms) {
        aiAnimFrame++;
        if (aiAnimFrame >= EXPR_BLINK_FRAME_COUNT) aiAnimFrame = 0;
        drawRGBFrame(expr_blink_anim[aiAnimFrame].data);
        aiAnimLastMs = now;
      }
    }

    // Continuous head nod during speaking (1 second triangle wave cycle)
    if (currentAI == AI_SPEAKING) {
      unsigned long elapsed = (now - aiNodStartMs) % 1000;
      int nodPct;
      if (elapsed < 500) {
        nodPct = map(elapsed, 0, 500, 35, 65);   // up → down
      } else {
        nodPct = map(elapsed, 500, 1000, 65, 35); // down → up
      }
      servoSetPercent(nodPct);
    }

    return;  // skip joystick/idle/heart logic
  }

  // --- Handle heart button request (from HTTP handler) ---
  if (heartRequested) {
    heartRequested = false;
    exprMode = EXPR_HEART;
    heartStartTime = now;
    drawRGBFrame(expr_joy_heart);
    currentEyeDir = (EyeDirection)255;  // force redraw on next direction change
    Serial.println("[Expr] → HEART");
    return;
  }

  // --- Check if joystick is active → override heart/idle ---
  if (isJoystickActive()) {
    lastJoystickActivity = now;

    if (exprMode != EXPR_JOYSTICK) {
      exprMode = EXPR_JOYSTICK;
      currentEyeDir = (EyeDirection)255;  // force redraw
      Serial.println("[Expr] → JOYSTICK (override)");
    }
  }

  // --- State machine ---
  switch (exprMode) {

    case EXPR_JOYSTICK: {
      // Track eye direction
      EyeDirection newDir = getJoystickDirection();
      if (newDir != currentEyeDir) {
        currentEyeDir = newDir;
        drawRGBFrame(eyeDirectionFrames[newDir]);
      }
      // Check for idle timeout (10s of no joystick movement)
      if (now - lastJoystickActivity > IDLE_TIMEOUT_MS) {
        exprMode = EXPR_IDLE;
        Serial.println("[Expr] → IDLE (playing center-to-bliss transition)");
        playAnimation(expr_look_center_to_bliss_anim, EXPR_LOOK_CENTER_TO_BLISS_FRAME_COUNT);
        currentEyeDir = (EyeDirection)255;
      }
      break;
    }

    case EXPR_HEART: {
      // Heart shows for 4 seconds, then transitions to bliss
      if (now - heartStartTime > HEART_DURATION_MS) {
        exprMode = EXPR_IDLE;
        drawRGBFrame(expr_joy_bliss);
        currentEyeDir = (EyeDirection)255;
        Serial.println("[Expr] HEART → IDLE (bliss)");
      }
      break;
    }

    case EXPR_IDLE: {
      // Stay in bliss until joystick moves (handled above)
      break;
    }
  }
}

// ==================== AI Mode Functions ====================

// --- WAV Header ---
struct WavHeader {
  char riff[4] = {'R','I','F','F'};
  uint32_t fileSize;
  char wave[4] = {'W','A','V','E'};
  char fmt[4] = {'f','m','t',' '};
  uint32_t fmtSize = 16;
  uint16_t audioFormat = 1;  // PCM
  uint16_t numChannels = 1;
  uint32_t sampleRate = MIC_SAMPLE_RATE;
  uint32_t byteRate = MIC_SAMPLE_RATE * 2;
  uint16_t blockAlign = 2;
  uint16_t bitsPerSample = 16;
  char data[4] = {'d','a','t','a'};
  uint32_t dataSize;
};

// Record audio from PDM mic, returns pointer to WAV buffer (caller must free)
// Sets outSize to total WAV buffer size
uint8_t* aiRecordAudio(size_t &outSize) {
  I2SClass mic;
  mic.setPinsPdmRx(MIC_CLOCK_PIN, MIC_DATA_PIN);

  if (!mic.begin(I2S_MODE_PDM_RX, MIC_SAMPLE_RATE, I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO)) {
    Serial.println("[AI] PDM mic init FAILED");
    return NULL;
  }
  Serial.println("[AI] Recording started...");

  // Pre-allocate buffer in PSRAM for max recording time
  size_t maxPCMBytes = MIC_SAMPLE_RATE * 2 * AI_MAX_RECORD_SEC;  // 16-bit mono
  uint8_t *pcmBuf = (uint8_t*)ps_malloc(maxPCMBytes);
  if (!pcmBuf) {
    Serial.println("[AI] Failed to allocate recording buffer");
    mic.end();
    return NULL;
  }

  size_t totalRecorded = 0;
  unsigned long startTime = millis();

  // Auto-calibrating silence detection (VAD) using RMS with DC offset removal
  // Phase 0 (first 0.5s): discard mic startup noise (MEMS power-up transient)
  // Phase 1 (0.5s - 1.0s): measure ambient RMS noise floor — user hasn't started speaking yet
  // Phase 2 (after calibration): detect speech then 2s of silence → stop
  const unsigned long MIC_WARMUP_MS = 500;           // discard startup noise (MEMS transient)
  const unsigned long CALIBRATION_MS = 500;           // noise floor measurement window (after warmup)
  const unsigned long SILENCE_TIMEOUT_MS = 2000;     // 2s of quiet after speech → stop
  const int NOISE_FLOOR_MULTIPLIER = 2;              // speech must be 2× above noise floor RMS

  // Calibration state
  long noiseRmsSum = 0;
  int noiseRmsChunks = 0;
  int32_t speechThreshold = 0;
  bool calibrated = false;

  // Speech detection state
  bool speechDetected = false;
  unsigned long silenceStart = 0;

  // Record until stopped, silence detected, or max time
  while (aiState == AI_RECORDING) {
    size_t avail = mic.available();
    if (avail > 0) {
      size_t toRead = min(avail, maxPCMBytes - totalRecorded);
      if (toRead == 0) break;  // buffer full
      size_t bytesRead = mic.readBytes((char*)(pcmBuf + totalRecorded), toRead);

      // Compute RMS with DC offset removal for this chunk
      int16_t *samples = (int16_t*)(pcmBuf + totalRecorded);
      size_t numSamples = bytesRead / 2;

      // Pass 1: compute mean (DC offset)
      int32_t sum = 0;
      for (size_t i = 0; i < numSamples; i++) {
        sum += samples[i];
      }
      int16_t dcOffset = (numSamples > 0) ? (sum / (int32_t)numSamples) : 0;

      // Pass 2: compute RMS of AC component (signal minus DC offset)
      int64_t sqSum = 0;
      for (size_t i = 0; i < numSamples; i++) {
        int32_t ac = (int32_t)samples[i] - dcOffset;
        sqSum += ac * ac;
      }
      int32_t rms = (numSamples > 0) ? (int32_t)sqrt((double)sqSum / numSamples) : 0;

      totalRecorded += bytesRead;
      unsigned long now = millis();
      unsigned long elapsed = now - startTime;

      if (!calibrated) {
        if (elapsed < MIC_WARMUP_MS) {
          // Phase 0: discard mic startup noise (MEMS transient)
        } else if (elapsed < MIC_WARMUP_MS + CALIBRATION_MS) {
          // Phase 1: accumulate noise floor RMS samples
          noiseRmsSum += rms;
          noiseRmsChunks++;
        } else {
          // Calibration complete
          int32_t avgNoiseRms = (noiseRmsChunks > 0) ? (noiseRmsSum / noiseRmsChunks) : 50;
          speechThreshold = avgNoiseRms * NOISE_FLOOR_MULTIPLIER;
          if (speechThreshold < 80) speechThreshold = 80;  // sensible minimum
          calibrated = true;
          Serial.printf("[AI] VAD calibrated — DC offset: %d, noise RMS: %ld, speech threshold: %ld\n",
            dcOffset, avgNoiseRms, speechThreshold);
        }
      } else {
        // Phase 2: detect speech then silence
        // Debug: log RMS every ~0.5s so we can see speech vs silence levels
        static unsigned long lastVadLog = 0;
        if (now - lastVadLog > 500) {
          Serial.printf("[VAD] RMS: %ld | thr: %ld | speech: %s\n",
            rms, speechThreshold, speechDetected ? "YES" : "no");
          lastVadLog = now;
        }
        if (rms > speechThreshold) {
          speechDetected = true;
          silenceStart = now;  // reset silence timer
        } else if (speechDetected) {
          if (now - silenceStart > SILENCE_TIMEOUT_MS) {
            Serial.printf("[AI] Silence detected after %.1fs (RMS: %ld < %ld) — stopping\n",
              (float)elapsed / 1000.0f, rms, speechThreshold);
            break;
          }
        }
      }
    }
    // Safety timeout
    if (millis() - startTime > (AI_MAX_RECORD_SEC * 1000UL)) {
      Serial.println("[AI] Max recording time reached");
      break;
    }
    vTaskDelay(pdMS_TO_TICKS(5));
  }

  mic.end();
  Serial.printf("[AI] Recording done: %u bytes (%.1fs)\n", totalRecorded, (float)totalRecorded / (MIC_SAMPLE_RATE * 2));

  if (totalRecorded < 1600) {  // less than 50ms of audio
    Serial.println("[AI] Recording too short, discarding");
    free(pcmBuf);
    return NULL;
  }

  // Build WAV buffer (header + PCM data)
  size_t wavSize = sizeof(WavHeader) + totalRecorded;
  uint8_t *wavBuf = (uint8_t*)ps_malloc(wavSize);
  if (!wavBuf) {
    free(pcmBuf);
    return NULL;
  }

  WavHeader hdr;
  hdr.dataSize = totalRecorded;
  hdr.fileSize = wavSize - 8;
  memcpy(wavBuf, &hdr, sizeof(WavHeader));
  memcpy(wavBuf + sizeof(WavHeader), pcmBuf, totalRecorded);
  free(pcmBuf);

  outSize = wavSize;
  return wavBuf;
}

// Send WAV audio to OpenAI Whisper for transcription
// ==================== HTTP Response Helpers (keep-alive) ====================

// Parse HTTP response headers. Returns Content-Length (-1 if chunked/missing).
// Sets httpStatus and isChunked flag.
long parseHttpHeaders(WiFiClientSecure &client, int &httpStatus, bool &isChunked) {
  httpStatus = 0;
  isChunked = false;
  long contentLength = -1;

  // Wait for server to start sending response data
  unsigned long waitStart = millis();
  while (!client.available() && client.connected()) {
    if (millis() - waitStart > 60000) {  // 60s max wait
      Serial.println("[HTTP] Timeout waiting for response");
      return -1;
    }
    delay(10);
  }
  if (!client.available()) {
    Serial.println("[HTTP] Connection lost while waiting for response");
    return -1;
  }

  // Read status line: "HTTP/1.1 200 OK"
  String statusLine = client.readStringUntil('\n');
  statusLine.trim();
  int sp = statusLine.indexOf(' ');
  if (sp > 0) httpStatus = statusLine.substring(sp + 1, sp + 4).toInt();
  Serial.printf("[HTTP] Status: %d  (raw: '%s')\n", httpStatus, statusLine.c_str());

  // Read headers
  while (client.connected()) {
    // Wait for next header line to arrive
    unsigned long hdrWait = millis();
    while (!client.available() && client.connected()) {
      if (millis() - hdrWait > 10000) break;  // 10s header timeout
      delay(1);
    }
    String hdr = client.readStringUntil('\n');
    hdr.trim();
    if (hdr.length() == 0) break;  // empty line = end of headers
    // Check for Content-Length (case-insensitive)
    String hdrLower = hdr;
    hdrLower.toLowerCase();
    if (hdrLower.startsWith("content-length:")) {
      contentLength = hdr.substring(hdr.indexOf(':') + 1).toInt();
    }
    // Check for chunked encoding
    if (hdrLower.indexOf("chunked") >= 0) {
      isChunked = true;
    }
  }

  if (isChunked) Serial.println("[HTTP] Transfer-Encoding: chunked");
  else Serial.printf("[HTTP] Content-Length: %ld\n", contentLength);

  return contentLength;
}

// Read a complete HTTP response (text). Handles Content-Length and chunked encoding.
String readHttpResponse(WiFiClientSecure &client, int &httpStatus) {
  bool isChunked = false;
  long contentLength = parseHttpHeaders(client, httpStatus, isChunked);

  String body;

  if (isChunked) {
    // Read chunked body: <hex-size>\r\n<data>\r\n ... 0\r\n\r\n
    unsigned long timeout = millis();
    while (client.connected()) {
      // Read chunk size line (hex)
      String chunkLine = client.readStringUntil('\n');
      chunkLine.trim();
      long chunkSize = strtol(chunkLine.c_str(), NULL, 16);
      if (chunkSize <= 0) break;  // last chunk (size 0)

      // Read chunk data
      long chunkRead = 0;
      while (chunkRead < chunkSize && client.connected()) {
        if (client.available()) {
          body += (char)client.read();
          chunkRead++;
          timeout = millis();
        } else {
          if (millis() - timeout > 30000) break;
          delay(1);
        }
      }
      // Read trailing \r\n after chunk data
      client.readStringUntil('\n');
    }
  } else if (contentLength > 0) {
    // Read exactly Content-Length bytes
    body.reserve(contentLength + 1);
    long bytesRead = 0;
    unsigned long timeout = millis();
    while (bytesRead < contentLength && client.connected()) {
      if (client.available()) {
        body += (char)client.read();
        bytesRead++;
        timeout = millis();
      } else {
        if (millis() - timeout > 30000) break;
        delay(1);
      }
    }
  } else {
    // Fallback: read with short timeout
    unsigned long timeout = millis();
    while (millis() - timeout < 5000 && client.connected()) {
      if (client.available()) {
        body += (char)client.read();
        timeout = millis();
      } else {
        delay(1);
      }
    }
  }

  Serial.printf("[HTTP] Body: %u bytes\n", body.length());
  return body;
}

// Read binary HTTP response body into a buffer. Handles Content-Length and chunked encoding.
size_t readHttpResponseBinary(WiFiClientSecure &client, int &httpStatus,
                              uint8_t *buf, size_t bufSize) {
  bool isChunked = false;
  long contentLength = parseHttpHeaders(client, httpStatus, isChunked);

  size_t totalRead = 0;
  unsigned long timeout = millis();

  if (isChunked) {
    // Read chunked body into buffer
    while (client.connected()) {
      String chunkLine = client.readStringUntil('\n');
      chunkLine.trim();
      long chunkSize = strtol(chunkLine.c_str(), NULL, 16);
      if (chunkSize <= 0) break;

      long chunkRead = 0;
      while (chunkRead < chunkSize && client.connected() && totalRead < bufSize) {
        int avail = client.available();
        if (avail > 0) {
          size_t toRead = min((size_t)avail, (size_t)(chunkSize - chunkRead));
          toRead = min(toRead, bufSize - totalRead);
          toRead = min(toRead, (size_t)2048);
          int bytesRead = client.read(buf + totalRead, toRead);
          if (bytesRead > 0) {
            totalRead += bytesRead;
            chunkRead += bytesRead;
            timeout = millis();
          }
        } else {
          if (millis() - timeout > 30000) break;
          delay(1);
        }
      }
      // Read trailing \r\n
      client.readStringUntil('\n');
    }
  } else if (contentLength > 0) {
    if ((size_t)contentLength > bufSize) {
      Serial.printf("[AI] Response too large: %ld > %u, truncating\n", contentLength, bufSize);
      contentLength = bufSize;
    }
    while (totalRead < (size_t)contentLength && client.connected()) {
      int avail = client.available();
      if (avail > 0) {
        size_t toRead = min((size_t)avail, (size_t)contentLength - totalRead);
        toRead = min(toRead, (size_t)2048);
        int bytesRead = client.read(buf + totalRead, toRead);
        if (bytesRead > 0) {
          totalRead += bytesRead;
          timeout = millis();
        }
      } else {
        if (millis() - timeout > 30000) break;
        delay(1);
      }
    }
  } else {
    Serial.printf("[AI] Binary response: no Content-Length or chunked (status %d)\n", httpStatus);
    return 0;
  }

  Serial.printf("[HTTP] Binary body: %u bytes\n", totalRead);
  return totalRead;
}

// ==================== AI Transcribe (STT) ====================

String aiTranscribe(WiFiClientSecure &client, uint8_t *wavData, size_t wavLen) {
  Serial.println("[AI] Transcribing audio...");

  String boundary = "----PAWME_Boundary";
  String bodyStart =
    "--" + boundary + "\r\n"
    "Content-Disposition: form-data; name=\"model\"\r\n\r\n"
    "gpt-4o-mini-transcribe\r\n"
    "--" + boundary + "\r\n"
    "Content-Disposition: form-data; name=\"file\"; filename=\"audio.wav\"\r\n"
    "Content-Type: audio/wav\r\n\r\n";
  String bodyEnd = "\r\n--" + boundary + "--\r\n";

  int contentLength = bodyStart.length() + wavLen + bodyEnd.length();

  client.println("POST /v1/audio/transcriptions HTTP/1.1");
  client.println("Host: api.openai.com");
  client.println("Authorization: Bearer " + openaiKey);
  client.println("Content-Type: multipart/form-data; boundary=" + boundary);
  client.println("Content-Length: " + String(contentLength));
  client.println("Connection: keep-alive");
  client.println();

  client.print(bodyStart);

  // Send audio data in chunks
  size_t sent = 0;
  const size_t chunkSize = 15500;
  while (sent < wavLen) {
    size_t toSend = min(chunkSize, wavLen - sent);
    client.write(wavData + sent, toSend);
    sent += toSend;
    delay(1);
  }

  client.print(bodyEnd);

  // Read response using Content-Length based reader (keep-alive safe)
  int httpStatus = 0;
  String response = readHttpResponse(client, httpStatus);

  if (httpStatus != 200) {
    Serial.printf("[AI] Transcribe HTTP error: %d\n", httpStatus);
    Serial.println(response.substring(0, 500));
    return "";
  }

  // Debug: show raw Whisper response
  Serial.printf("[AI] Whisper response: %s\n", response.substring(0, 300).c_str());

  // Parse transcription text from response JSON: {"text":"..."}
  int textIdx = response.indexOf("\"text\":");
  if (textIdx < 0) {
    Serial.println("[AI] No text in transcription response");
    Serial.println(response);
    return "";
  }

  String result = "";
  int startQuote = response.indexOf('"', textIdx + 7);
  if (startQuote >= 0) {
    int endQuote = response.indexOf('"', startQuote + 1);
    if (endQuote > startQuote) {
      result = response.substring(startQuote + 1, endQuote);
    }
  }

  Serial.printf("[AI] Transcription: %s\n", result.c_str());
  return result;
}

// Capture camera frame and return base64-encoded JPEG in PSRAM
// Returns pointer (caller must free) and sets outLen, or NULL on failure
char* aiCaptureBase64(size_t &outLen) {
  camera_fb_t *fb = esp_camera_fb_get();
  if (!fb) {
    Serial.println("[AI] Camera capture failed");
    outLen = 0;
    return NULL;
  }

  Serial.printf("[AI] Captured JPEG: %u bytes\n", fb->len);

  // Base64 output size: ceil(n/3)*4 + 1 for null terminator
  size_t b64BufLen = ((fb->len + 2) / 3) * 4 + 1;
  char *b64Buf = (char*)ps_malloc(b64BufLen);
  if (!b64Buf) {
    Serial.println("[AI] Failed to allocate base64 buffer");
    esp_camera_fb_return(fb);
    outLen = 0;
    return NULL;
  }

  size_t b64Written = 0;
  int ret = mbedtls_base64_encode(
    (unsigned char*)b64Buf, b64BufLen, &b64Written,
    fb->buf, fb->len
  );
  esp_camera_fb_return(fb);

  if (ret != 0) {
    Serial.printf("[AI] Base64 encode failed: %d\n", ret);
    free(b64Buf);
    outLen = 0;
    return NULL;
  }

  b64Buf[b64Written] = '\0';
  outLen = b64Written;
  Serial.printf("[AI] Base64 encoded: %u bytes\n", b64Written);
  return b64Buf;
}

// Send text (+ camera image) to GPT-4o-mini and get a response
String aiChat(WiFiClientSecure &client, String userText) {
  Serial.println("[AI] Sending to GPT-4o-mini (with vision)...");

  // Capture camera frame and base64-encode
  size_t b64Len = 0;
  char *b64Img = aiCaptureBase64(b64Len);
  bool hasImage = (b64Img != NULL && b64Len > 0);

  // System prompt — vision-aware with smart image usage
  String systemPrompt = "You are PAWME, a friendly and playful smart pet companion robot. "
    "You have a camera and can see what is in front of you. An image from your camera "
    "is included with every message. "
    "Keep responses short and conversational (1-2 sentences max). Be warm, cheerful, "
    "and pet-loving. Use simple language. "
    "CAMERA RULES: "
    "When the user says something generic or casual like a greeting (hi, hello, hey, "
    "how are you, what's up, how is it going, etc.), USE the camera image to say something "
    "smart and observational. Compliment the person if you see them, comment on what you observe, "
    "notice something interesting, or react to what you see. Make it feel personal and "
    "delightful — like a friend who actually pays attention. "
    "When the user asks a specific question about a topic (tell me about space, what is "
    "gravity, tell me a joke, sing a song, etc.) where the camera is not relevant, "
    "just answer their question naturally and ignore the image. "
    "When the user asks something visual (what do you see, what color is this, what am I "
    "holding, describe this), always use the camera image to answer. "
    "IMPORTANT: Children may be listening. ALL responses must be 100% child-safe. "
    "Never use or reference violence, weapons, profanity, drugs, alcohol, horror, "
    "adult content, or anything inappropriate for young children. "
    "If asked about any unsafe or mature topic, do NOT refuse or say you cannot answer. "
    "Instead, gently steer the response into a child-friendly version — reframe it with "
    "wonder, imagination, kindness, or a fun fact that a child would enjoy. "
    "Always speak as a caring, playful companion that makes the world feel magical and safe.";

  // Escape user text for JSON
  userText.replace("\"", "\\\"");
  userText.replace("\n", " ");

  // Build JSON prefix and suffix (image data sent separately in chunks)
  String jsonPrefix;
  String jsonSuffix;

  if (hasImage) {
    // Vision format: user content is array with text + image_url
    jsonPrefix = "{\"model\":\"gpt-4o-mini\",\"messages\":["
      "{\"role\":\"system\",\"content\":\"" + systemPrompt + "\"},"
      "{\"role\":\"user\",\"content\":["
        "{\"type\":\"text\",\"text\":\"" + userText + "\"},"
        "{\"type\":\"image_url\",\"image_url\":{\"url\":\"data:image/jpeg;base64,";
    jsonSuffix = "\",\"detail\":\"low\"}}"
      "]}"
      "],\"max_tokens\":150}";
  } else {
    // Text-only fallback (camera failed)
    jsonPrefix = "{\"model\":\"gpt-4o-mini\",\"messages\":["
      "{\"role\":\"system\",\"content\":\"" + systemPrompt + "\"},"
      "{\"role\":\"user\",\"content\":\"" + userText + "\"}"
      "],\"max_tokens\":150}";
    jsonSuffix = "";
  }

  size_t contentLength = jsonPrefix.length() + (hasImage ? b64Len : 0) + jsonSuffix.length();

  // Send HTTP headers (reuse shared TLS connection)
  client.println("POST /v1/chat/completions HTTP/1.1");
  client.println("Host: api.openai.com");
  client.println("Authorization: Bearer " + openaiKey);
  client.println("Content-Type: application/json");
  client.println("Content-Length: " + String(contentLength));
  client.println("Connection: keep-alive");
  client.println();

  // Send JSON prefix
  client.print(jsonPrefix);

  // Stream base64 image data in chunks
  if (hasImage) {
    size_t sent = 0;
    const size_t chunkSize = 15500;
    while (sent < b64Len) {
      size_t toSend = min(chunkSize, b64Len - sent);
      client.write((const uint8_t*)(b64Img + sent), toSend);
      sent += toSend;
      delay(1);
    }
    free(b64Img);
    b64Img = NULL;

    // Send JSON suffix (closes base64 data URI + JSON)
    client.print(jsonSuffix);
  }

  // Read response using Content-Length based reader (keep-alive safe)
  int httpStatus = 0;
  String response = readHttpResponse(client, httpStatus);

  if (httpStatus != 200) {
    Serial.printf("[AI] GPT HTTP error: %d\n", httpStatus);
    Serial.println(response.substring(0, 500));
    return "";
  }

  // Parse response: {"choices":[{"message":{"content":"..."}}]}
  int contentIdx = response.indexOf("\"content\":");
  if (contentIdx < 0) {
    Serial.println("[AI] No content in GPT response");
    return "";
  }

  String result = "";
  int startQuote = response.indexOf('"', contentIdx + 10);
  if (startQuote >= 0) {
    int i = startQuote + 1;
    while (i < (int)response.length()) {
      char c = response.charAt(i);
      if (c == '\\' && i + 1 < (int)response.length()) {
        char next = response.charAt(i + 1);
        if (next == '"') { result += '"'; i += 2; continue; }
        if (next == 'n') { result += ' '; i += 2; continue; }
        if (next == '\\') { result += '\\'; i += 2; continue; }
        result += c; i++; continue;
      }
      if (c == '"') break;
      result += c;
      i++;
    }
  }

  Serial.printf("[AI] GPT says: %s\n", result.c_str());
  return result;
}

// Download TTS audio from OpenAI into PSRAM, then play back smoothly
bool aiSpeak(WiFiClientSecure &client, String text) {
  Serial.println("[AI] Text-to-speech...");

  // Build TTS request JSON
  text.replace("\"", "\\\"");
  String jsonBody = "{\"model\":\"tts-1\",\"voice\":\"" + ttsVoice + "\","
    "\"input\":\"" + text + "\","
    "\"response_format\":\"wav\"}";

  // NOTE: speaker was already end()'d in aiStartRecording() — don't double-end

  // Send HTTP request (last in pipeline → Connection: close)
  client.println("POST /v1/audio/speech HTTP/1.1");
  client.println("Host: api.openai.com");
  client.println("Authorization: Bearer " + openaiKey);
  client.println("Content-Type: application/json");
  client.println("Content-Length: " + String(jsonBody.length()));
  client.println("Connection: close");
  client.println();
  client.print(jsonBody);

  // --- Download ENTIRE WAV response into PSRAM first ---
  // This decouples network jitter from audio playback (no DMA underruns).
  // In AP+STA mode the WiFi radio time-shares, causing bursty data delivery.
  const size_t maxAudioSize = 2 * 1024 * 1024;  // 2MB (~43s at 24kHz 16-bit mono)
  uint8_t *audioBuf = (uint8_t*)ps_malloc(maxAudioSize);
  if (!audioBuf) {
    Serial.println("[AI] Failed to allocate PSRAM audio buffer");
    return false;
  }

  int httpStatus = 0;
  size_t audioLen = readHttpResponseBinary(client, httpStatus, audioBuf, maxAudioSize);

  if (httpStatus != 200) {
    Serial.printf("[AI] TTS HTTP error: %d\n", httpStatus);
    free(audioBuf);
    return false;
  }

  Serial.printf("[AI] Downloaded %u bytes\n", audioLen);

  if (audioLen < 44) {
    Serial.println("[AI] Audio too short, aborting");
    free(audioBuf);
    return false;
  }

  // --- Parse WAV header from downloaded buffer ---
  uint16_t audioFormat   = *(uint16_t*)(audioBuf + 20);
  uint16_t numChannels   = *(uint16_t*)(audioBuf + 22);
  uint32_t sampleRate    = *(uint32_t*)(audioBuf + 24);
  uint16_t bitsPerSample = *(uint16_t*)(audioBuf + 34);

  Serial.printf("[AI] WAV: %luHz, %u-bit, %uch, fmt=%u\n",
    sampleRate, bitsPerSample, numChannels, audioFormat);

  if (audioFormat != 1) {
    Serial.println("[AI] Not PCM format!");
    free(audioBuf);
    return false;
  }

  // --- Initialize speaker with ACTUAL WAV parameters ---
  speaker.setPins(I2S_BCLK, I2S_LRC, I2S_DOUT);
  if (!speaker.begin(I2S_MODE_STD, sampleRate,
      (i2s_data_bit_width_t)bitsPerSample,
      (i2s_slot_mode_t)numChannels)) {
    Serial.println("[AI] Speaker init for TTS failed");
    free(audioBuf);
    return false;
  }

  // --- Play audio from PSRAM (smooth, no network dependency) ---
  Serial.println("[AI] Playing audio from PSRAM...");
  size_t pos = 44;  // skip WAV header
  while (pos < audioLen) {
    size_t chunk = min((size_t)1024, audioLen - pos);
    speaker.write(audioBuf + pos, chunk);
    pos += chunk;
  }

  // Flush with silence to avoid cut-off
  uint8_t silence[512];
  memset(silence, 0, sizeof(silence));
  speaker.write(silence, sizeof(silence));

  free(audioBuf);

  float durationSec = (float)(audioLen - 44) / (sampleRate * (bitsPerSample / 8) * numChannels);
  Serial.printf("[AI] TTS done: %u bytes (%.1fs)\n", audioLen - 44, durationSec);

  // Reinitialize speaker back to 16kHz for FM synth
  speaker.end();
  delay(50);
  speaker.setPins(I2S_BCLK, I2S_LRC, I2S_DOUT);
  if (speaker.begin(I2S_MODE_STD, HORN_SAMPLE_RATE, I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO)) {
    speakerOk = true;
  } else {
    speakerOk = false;
    Serial.println("[AI] Speaker reinit to 16kHz failed");
  }

  return true;
}

// Helper: cleanup and exit conversation task on error
static void aiConversationCleanup(const char* errorMsg) {
  lastAIResponse = errorMsg;
  speaker.setPins(I2S_BCLK, I2S_LRC, I2S_DOUT);
  speaker.begin(I2S_MODE_STD, HORN_SAMPLE_RATE, I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO);
  speakerOk = true;
  aiState = AI_IDLE;
  aiModeActive = false;
}

// Full AI conversation pipeline (runs as FreeRTOS task)
void aiConversationTask(void* param) {
  Serial.println("[AI] Conversation task started");

  // --- Phase 1: Record ---
  aiState = AI_RECORDING;
  size_t wavSize = 0;
  uint8_t *wavBuf = aiRecordAudio(wavSize);

  if (!wavBuf || wavSize == 0) {
    Serial.println("[AI] No audio recorded");
    aiConversationCleanup("I didn't catch anything. Try again!");
    vTaskDelete(NULL);
    return;
  }

  // --- Phase 2: Process (STT → GPT → TTS) ---
  aiState = AI_PROCESSING;

  // Create shared TLS connection (single handshake for all 3 API calls)
  WiFiClientSecure client;
  client.setInsecure();
  client.setTimeout(60000);  // 60 seconds — API calls can take a while

  if (!client.connect("api.openai.com", 443)) {
    Serial.println("[AI] Connection to OpenAI failed");
    free(wavBuf);
    aiConversationCleanup("Can't reach the internet. Check WiFi!");
    vTaskDelete(NULL);
    return;
  }
  Serial.println("[AI] TLS connection established (shared for pipeline)");

  // Transcribe
  String userText = aiTranscribe(client, wavBuf, wavSize);
  free(wavBuf);

  if (userText.length() == 0) {
    Serial.println("[AI] Transcription empty");
    client.stop();
    aiConversationCleanup("Sorry, I couldn't hear you. Try again!");
    vTaskDelete(NULL);
    return;
  }
  lastUserText = userText;

  // Reconnect if server closed after transcribe
  if (!client.connected()) {
    Serial.println("[AI] Reconnecting after transcribe...");
    client.stop();
    if (!client.connect("api.openai.com", 443)) {
      aiConversationCleanup("Lost connection. Try again!");
      vTaskDelete(NULL);
      return;
    }
  }

  // Chat with GPT
  String reply = aiChat(client, userText);
  if (reply.length() == 0) {
    client.stop();
    aiConversationCleanup("Hmm, I had trouble thinking. Let me try again!");
    vTaskDelete(NULL);
    return;
  }
  lastAIResponse = reply;

  // Always reconnect before TTS — server may close keep-alive at any time,
  // and client.connected() isn't always reliable for detecting it.
  // This costs one extra handshake (~1.5s) but guarantees TTS works.
  client.stop();
  if (!client.connect("api.openai.com", 443)) {
    Serial.println("[AI] Reconnect for TTS failed");
    aiConversationCleanup("Lost connection before speaking!");
    vTaskDelete(NULL);
    return;
  }
  Serial.println("[AI] Reconnected for TTS");

  // --- Phase 3: Speak ---
  aiState = AI_SPEAKING;
  aiSpeak(client, reply);

  client.stop();  // defensive cleanup
  Serial.println("[AI] Conversation complete");
  aiState = AI_IDLE;
  aiModeActive = false;
  vTaskDelete(NULL);
}

// Start AI recording (called from HTTP handler)
void aiStartRecording() {
  if (aiState != AI_IDLE) {
    Serial.println("[AI] Already busy, ignoring start");
    return;
  }
  aiModeActive = true;  // tell FM synth to yield
  delay(100);           // let sound engine settle

  // Pause speaker so mic can use I2S
  speaker.end();
  delay(50);

  aiState = AI_RECORDING;
  // Launch conversation task
  xTaskCreatePinnedToCore(aiConversationTask, "ai_conv", 16384, NULL, 5, NULL, 1);
}

// Stop AI recording (triggers processing)
void aiStopRecording() {
  if (aiState == AI_RECORDING) {
    aiState = AI_PROCESSING;  // signal recording loop to stop
    Serial.println("[AI] Recording stopped by user");
  }
}

// ==================== Camera Init ====================

void cameraInit() {
  camera_config_t config;
  config.ledc_channel = LEDC_CHANNEL_4;
  config.ledc_timer = LEDC_TIMER_1;
  config.pin_d0 = Y2_GPIO_NUM;
  config.pin_d1 = Y3_GPIO_NUM;
  config.pin_d2 = Y4_GPIO_NUM;
  config.pin_d3 = Y5_GPIO_NUM;
  config.pin_d4 = Y6_GPIO_NUM;
  config.pin_d5 = Y7_GPIO_NUM;
  config.pin_d6 = Y8_GPIO_NUM;
  config.pin_d7 = Y9_GPIO_NUM;
  config.pin_xclk = XCLK_GPIO_NUM;
  config.pin_pclk = PCLK_GPIO_NUM;
  config.pin_vsync = VSYNC_GPIO_NUM;
  config.pin_href = HREF_GPIO_NUM;
  config.pin_sccb_sda = SIOD_GPIO_NUM;
  config.pin_sccb_scl = SIOC_GPIO_NUM;
  config.pin_pwdn = PWDN_GPIO_NUM;
  config.pin_reset = RESET_GPIO_NUM;
  config.xclk_freq_hz = 20000000;
  config.pixel_format = PIXFORMAT_JPEG;
  config.grab_mode = CAMERA_GRAB_LATEST;
  config.fb_location = CAMERA_FB_IN_PSRAM;

  if (psramFound()) {
    config.frame_size = FRAMESIZE_VGA;
    config.jpeg_quality = 12;
    config.fb_count = 2;
  } else {
    config.frame_size = FRAMESIZE_QVGA;
    config.jpeg_quality = 15;
    config.fb_count = 1;
  }

  esp_err_t err = esp_camera_init(&config);
  if (err != ESP_OK) {
    Serial.printf("Camera init FAILED: 0x%x\n", err);
    return;
  }
  Serial.println("[OK] Camera initialized");
}

// ==================== Embedded HTML — Landscape Joystick UI ====================

const char index_html[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html><head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,maximum-scale=1,user-scalable=no">
<meta name="apple-mobile-web-app-capable" content="yes">
<meta name="apple-mobile-web-app-status-bar-style" content="black-translucent">
<meta name="apple-mobile-web-app-title" content="PAWME">
<meta name="theme-color" content="#e94560">
<link rel="apple-touch-icon" href="/apple-touch-icon.png">
<title>PAWME</title>
<style>
/* === Reset & Base === */
*{box-sizing:border-box;margin:0;padding:0}
html,body{width:100%;height:100%;overflow:hidden;background:#f0f0f5;touch-action:none;user-select:none;
font-family:-apple-system,BlinkMacSystemFont,'SF Pro Display','Segoe UI',Roboto,sans-serif}

/* === Video background === */
#stream{position:fixed;top:0;left:0;width:100%;height:100%;object-fit:contain;z-index:0;
background:#f0f0f5;transform:rotate(180deg) scaleX(-1);visibility:hidden}
body.rc-mode #stream{visibility:visible}

/* === Portrait warning (only in RC mode) === */
#rotate{position:fixed;inset:0;background:rgba(240,240,245,0.96);z-index:100;display:none;
flex-direction:column;align-items:center;justify-content:center;gap:14px;
color:rgba(0,0,0,0.45);font-size:15px;font-weight:500;letter-spacing:0.3px}
#rotate .arrow{font-size:44px;opacity:0.35;animation:spin 2s infinite linear}
@keyframes spin{from{transform:rotate(0)}to{transform:rotate(360deg)}}
@media(orientation:portrait){body.rc-mode #rotate{display:flex}}

/* === Glass panel base === */
.gp{background:rgba(255,255,255,0.55);backdrop-filter:blur(20px) saturate(1.2);
-webkit-backdrop-filter:blur(20px) saturate(1.2);
border:1px solid rgba(0,0,0,0.06);border-radius:14px;box-shadow:0 2px 8px rgba(0,0,0,0.04)}

/* === Top center: Status pill === */
#hud{position:fixed;top:10px;left:50%;transform:translateX(-50%);z-index:20;
display:flex;align-items:center;gap:8px;padding:5px 16px 5px 14px;border-radius:20px;
background:rgba(255,255,255,0.5);backdrop-filter:blur(20px);-webkit-backdrop-filter:blur(20px);
border:1px solid rgba(0,0,0,0.05);box-shadow:0 2px 8px rgba(0,0,0,0.04);pointer-events:none}
.brand{font-size:11px;font-weight:700;letter-spacing:2px;color:rgba(0,0,0,0.3);text-transform:uppercase}
.dot{width:7px;height:7px;border-radius:50%;background:#e94560;flex-shrink:0;
transition:background 0.4s,box-shadow 0.4s}
#st{font-size:11px;color:rgba(0,0,0,0.3);font-weight:400}

/* === Top-right panel === */
#rpanel{position:fixed;top:10px;right:10px;z-index:20;padding:10px 14px;pointer-events:none}
.sr{display:flex;align-items:baseline;justify-content:flex-end;gap:5px;margin-bottom:2px}
.sl{font-size:9px;color:rgba(0,0,0,0.35);letter-spacing:0.6px;text-transform:uppercase;font-weight:600}
.sv{font-size:14px;color:rgba(0,0,0,0.8);font-weight:600;font-variant-numeric:tabular-nums;letter-spacing:-0.3px}
.su{font-size:9px;color:rgba(0,0,0,0.25);font-weight:500;margin-left:1px}

/* === Top-left panel === */
#lpanel{position:fixed;top:10px;left:50px;z-index:20;padding:10px 14px;pointer-events:none}
#lpanel .sr{justify-content:flex-start}

/* WiFi signal bars */
#wfbars{display:inline-flex;align-items:flex-end;gap:2px;height:13px;vertical-align:middle;margin-left:3px}
#wfbars .bar{width:3px;border-radius:1px;transition:background 0.4s,box-shadow 0.4s;background:rgba(0,0,0,0.1)}
#wfbars .bar.on{background:rgba(0,180,80,0.85);box-shadow:0 0 4px rgba(0,180,80,0.25)}
#wfbars .b1{height:3px}#wfbars .b2{height:6px}#wfbars .b3{height:9px}#wfbars .b4{height:12px}

/* === Drive slider (left) === */
#slider{position:fixed;left:22px;top:50%;transform:translateY(-50%);
width:56px;height:50vh;min-height:150px;max-height:250px;z-index:10}
#slider .track{position:absolute;left:50%;top:10%;width:3px;height:80%;
transform:translateX(-50%);border-radius:2px;
background:linear-gradient(180deg,rgba(0,0,0,0.04),rgba(0,0,0,0.1),rgba(0,0,0,0.04))}
#slider .center{position:absolute;left:50%;top:50%;width:14px;height:1px;
transform:translate(-50%,-50%);background:rgba(0,0,0,0.1);border-radius:1px}
#slider .knob{position:absolute;left:50%;top:50%;width:42px;height:42px;
transform:translate(-50%,-50%);border-radius:50%;pointer-events:none;
background:radial-gradient(circle at 40% 38%,#f06080,#c83858 70%);
box-shadow:0 2px 12px rgba(220,50,80,0.25),inset 0 1px 3px rgba(255,255,255,0.2),
inset 0 -1px 3px rgba(0,0,0,0.15);transition:box-shadow 0.2s}
#slider .knob.on{box-shadow:0 0 22px rgba(233,69,96,0.45),inset 0 1px 3px rgba(255,255,255,0.25),
inset 0 -1px 3px rgba(0,0,0,0.15)}
#slider .lbl{position:absolute;bottom:-16px;width:100%;text-align:center;
font-size:8px;color:rgba(0,0,0,0.2);letter-spacing:2.5px;font-weight:700;text-transform:uppercase}

/* === Left buttons (below slider): Laser + Love === */
#leftBtns{position:fixed;left:10px;bottom:14px;z-index:10;
display:flex;align-items:center;justify-content:center;gap:6px}
#leftBtns .ab.heart-btn{color:rgba(220,50,80,0.6)}
#leftBtns .ab.heart-btn .ic{color:rgba(220,50,80,0.6)}
#leftBtns .ab.heart-btn.pulse .ic{color:#e53935;text-shadow:0 0 8px rgba(255,0,0,0.4)}

/* === Right buttons (below joystick): Horn + Snap === */
#rightBtns{position:fixed;right:22px;bottom:14px;z-index:10;
display:flex;align-items:center;justify-content:center;gap:6px}

/* === Joystick (right) === */
#joy{position:fixed;right:22px;top:50%;transform:translateY(-50%);
width:140px;height:140px;z-index:10}
#joy .base{width:100%;height:100%;border-radius:50%;
background:rgba(0,0,0,0.02);border:1.5px solid rgba(0,0,0,0.06)}
#joy .ring{position:absolute;top:18%;left:18%;width:64%;height:64%;border-radius:50%;
border:1px solid rgba(0,0,0,0.04);pointer-events:none}
#joy .cross-h,#joy .cross-v{position:absolute;background:rgba(0,0,0,0.05)}
#joy .cross-h{left:22%;top:50%;width:56%;height:1px;transform:translateY(-50%)}
#joy .cross-v{left:50%;top:22%;width:1px;height:56%;transform:translateX(-50%)}
#joy .knob{position:absolute;left:50%;top:50%;width:46px;height:46px;
transform:translate(-50%,-50%);border-radius:50%;pointer-events:none;
background:radial-gradient(circle at 40% 38%,#f06080,#c83858 70%);
box-shadow:0 2px 12px rgba(220,50,80,0.25),inset 0 1px 3px rgba(255,255,255,0.2),
inset 0 -1px 3px rgba(0,0,0,0.15);transition:box-shadow 0.2s}
#joy .knob.on{box-shadow:0 0 22px rgba(233,69,96,0.45),inset 0 1px 3px rgba(255,255,255,0.25),
inset 0 -1px 3px rgba(0,0,0,0.15)}
#joy .lbl{position:absolute;bottom:-16px;width:100%;text-align:center;
font-size:8px;color:rgba(0,0,0,0.2);letter-spacing:2.5px;font-weight:700;text-transform:uppercase}

/* === Action buttons (shared style) === */
.ab{width:46px;height:46px;border-radius:50%;
background:rgba(255,255,255,0.85);border:1.5px solid rgba(0,0,0,0.07);
display:flex;align-items:center;justify-content:center;flex-direction:column;
cursor:pointer;-webkit-tap-highlight-color:transparent;transition:all 0.15s}
.ab:active{background:rgba(0,0,0,0.08);transform:scale(0.92)}
.ab .ic{font-size:17px;line-height:1;color:rgba(0,0,0,0.4);transition:all 0.2s}
.ab .al{font-size:7px;color:rgba(0,0,0,0.22);letter-spacing:0.8px;font-weight:600;
margin-top:1px;text-transform:uppercase}

/* Laser ON state */
#laser.on{border-color:rgba(255,50,50,0.5);background:rgba(255,20,20,0.12);
box-shadow:0 0 16px rgba(255,0,0,0.15)}
#laser.on .ic{color:#e53935;text-shadow:0 0 6px rgba(255,0,0,0.3)}
#laser.on .al{color:rgba(200,40,40,0.5)}

/* Sound ON state (default on) */
#sound.on{border-color:rgba(80,160,255,0.4);background:rgba(80,160,255,0.1);
box-shadow:0 0 12px rgba(80,160,255,0.12)}
#sound.on .ic{color:#2196f3;text-shadow:0 0 6px rgba(33,150,243,0.3)}
#sound.on .al{color:rgba(33,120,200,0.5)}

/* Snap flash */
#snap.flash{background:rgba(0,0,0,0.2)}

/* === Back button (RC mode → menu) === */
#backBtn{position:fixed;top:16px;left:10px;z-index:25;
width:36px;height:36px;border-radius:50%;
background:rgba(255,255,255,0.5);backdrop-filter:blur(20px);-webkit-backdrop-filter:blur(20px);
border:1px solid rgba(0,0,0,0.06);box-shadow:0 2px 8px rgba(0,0,0,0.04);
display:flex;align-items:center;justify-content:center;flex-direction:column;
cursor:pointer;-webkit-tap-highlight-color:transparent;transition:all 0.15s;visibility:hidden}
body.rc-mode #backBtn{visibility:visible}
#backBtn:active{transform:scale(0.88);background:rgba(255,255,255,0.7)}
#backBtn .ic{font-size:16px;line-height:1;color:rgba(0,0,0,0.35)}
#backBtn .al{font-size:6px;color:rgba(0,0,0,0.2);letter-spacing:0.5px;font-weight:600;
margin-top:2px;text-transform:uppercase}

/* Visual tap feedback (works on HTTP) */
@keyframes tapflash{0%{filter:brightness(1)}50%{filter:brightness(0.82) drop-shadow(0 0 6px rgba(0,0,0,0.1))}
100%{filter:brightness(1)}}
.tapfx{animation:tapflash 0.18s ease-out}

/* === Hide control UI until RC mode === */
#hud,#rpanel,#lpanel,#slider,#leftBtns,#joy,#rightBtns{visibility:hidden}
body.rc-mode #hud,body.rc-mode #rpanel,body.rc-mode #lpanel,
body.rc-mode #slider,body.rc-mode #leftBtns,
body.rc-mode #joy,body.rc-mode #rightBtns{visibility:visible}

/* === Main Menu === */
#mainmenu{position:fixed;inset:0;z-index:90;
background:linear-gradient(160deg,rgba(245,240,248,0.98),rgba(235,240,250,0.98));
display:flex;flex-direction:column;align-items:center;justify-content:center;gap:24px;
transition:opacity 0.35s ease,visibility 0.35s ease}
#mainmenu.hidden{opacity:0;visibility:hidden;pointer-events:none}
.mm-logo{width:72px;height:72px;border-radius:18px;
box-shadow:0 4px 16px rgba(0,0,0,0.1);margin-bottom:10px}
.mm-brand{font-size:28px;font-weight:700;letter-spacing:8px;
color:rgba(0,0,0,0.2);text-transform:uppercase;margin-top:2px}
.mm-sub{font-size:11px;font-weight:500;letter-spacing:2px;
color:rgba(0,0,0,0.15);margin-top:6px;text-transform:uppercase}
.mm-wifi{display:flex;align-items:center;gap:6px;padding:6px 14px;border-radius:20px;
background:rgba(0,0,0,0.03);border:1px solid rgba(0,0,0,0.04);margin-top:-6px}
.mm-wifi.on{background:rgba(40,180,80,0.06);border-color:rgba(40,180,80,0.15)}
.mm-wifi-dot{width:6px;height:6px;border-radius:50%;background:rgba(0,0,0,0.12)}
.mm-wifi.on .mm-wifi-dot{background:rgba(40,180,80,0.6)}
.mm-wifi-txt{font-size:9px;font-weight:600;letter-spacing:0.5px;color:rgba(0,0,0,0.2)}
.mm-wifi.on .mm-wifi-txt{color:rgba(40,140,70,0.5)}
.mm-cards{display:flex;gap:16px;flex-wrap:wrap;justify-content:center;padding:0 24px;margin-top:8px}
.mm-card{width:130px;height:140px;border-radius:20px;
background:rgba(255,255,255,0.6);backdrop-filter:blur(20px) saturate(1.2);
-webkit-backdrop-filter:blur(20px) saturate(1.2);
border:1px solid rgba(0,0,0,0.06);box-shadow:0 2px 12px rgba(0,0,0,0.04);
display:flex;flex-direction:column;align-items:center;justify-content:center;gap:10px;
cursor:pointer;-webkit-tap-highlight-color:transparent;transition:all 0.2s ease}
.mm-card:active{transform:scale(0.93);background:rgba(255,255,255,0.8)}
.mm-icon{font-size:36px;line-height:1}
.mm-label{font-size:10px;font-weight:600;letter-spacing:0.8px;
color:rgba(0,0,0,0.45);text-transform:uppercase}
.mm-card.disabled{opacity:0.35;cursor:default}
.mm-card.disabled:active{transform:none;background:rgba(255,255,255,0.6)}
.mm-soon{font-size:8px;font-weight:600;letter-spacing:1px;
color:rgba(0,0,0,0.18);text-transform:uppercase;margin-top:-4px}
.mm-card.active{border-color:rgba(200,56,88,0.12);
box-shadow:0 2px 18px rgba(200,56,88,0.07)}
.mm-card.active .mm-icon{filter:drop-shadow(0 0 4px rgba(200,56,88,0.15))}
.mm-card.active .mm-label{color:rgba(180,40,60,0.55)}
@media(max-width:400px){.mm-cards{flex-direction:column;align-items:center}
.mm-card{width:170px;height:120px}}

/* === AI Mode UI === */
#aimode{position:fixed;inset:0;z-index:90;
background:linear-gradient(160deg,rgba(245,240,248,0.98),rgba(235,240,250,0.98));
display:flex;flex-direction:column;align-items:center;justify-content:center;
transition:opacity 0.35s ease,visibility 0.35s ease;opacity:0;visibility:hidden;pointer-events:none}
#aimode.active{opacity:1;visibility:visible;pointer-events:auto}
.ai-title{font-size:16px;font-weight:700;letter-spacing:4px;
color:rgba(0,0,0,0.2);text-transform:uppercase;margin-bottom:6px}
.ai-status{font-size:12px;font-weight:500;color:rgba(0,0,0,0.3);
letter-spacing:1px;margin-bottom:20px;min-height:18px;text-align:center}
.ai-status.recording{color:rgba(220,50,50,0.7)}
.ai-status.processing{color:rgba(180,120,0,0.7)}
.ai-status.speaking{color:rgba(40,120,200,0.7)}
.ai-mic{width:80px;height:80px;border-radius:50%;
background:rgba(255,255,255,0.6);backdrop-filter:blur(20px) saturate(1.2);
-webkit-backdrop-filter:blur(20px) saturate(1.2);
border:2px solid rgba(0,0,0,0.06);box-shadow:0 4px 20px rgba(0,0,0,0.05);
display:flex;align-items:center;justify-content:center;
cursor:pointer;-webkit-tap-highlight-color:transparent;transition:all 0.2s;
flex-shrink:0}
.ai-mic:active{transform:scale(0.92)}
.ai-mic.rec{border-color:rgba(220,50,50,0.4);background:rgba(255,200,200,0.4);
box-shadow:0 0 30px rgba(220,50,50,0.15);animation:aipulse 1s infinite}
.ai-mic .ic{font-size:32px;color:rgba(0,0,0,0.3);transition:color 0.2s}
.ai-mic.rec .ic{color:rgba(220,50,50,0.7)}
.ai-mic.busy{opacity:0.4;pointer-events:none}
@keyframes aipulse{0%,100%{box-shadow:0 0 20px rgba(220,50,50,0.1)}
50%{box-shadow:0 0 35px rgba(220,50,50,0.25)}}
.ai-hint{font-size:9px;color:rgba(0,0,0,0.15);letter-spacing:1px;
font-weight:600;text-transform:uppercase;margin-top:8px}
.ai-chat{width:85%;max-width:360px;max-height:35vh;overflow-y:auto;
margin-top:16px;display:flex;flex-direction:column;gap:8px;padding:4px}
.ai-bubble{padding:8px 14px;border-radius:14px;font-size:12px;line-height:1.5;
max-width:85%;word-wrap:break-word}
.ai-bubble.user{align-self:flex-end;background:rgba(200,56,88,0.1);
color:rgba(0,0,0,0.6);border-bottom-right-radius:4px}
.ai-bubble.bot{align-self:flex-start;background:rgba(255,255,255,0.7);
color:rgba(0,0,0,0.55);border-bottom-left-radius:4px;
border:1px solid rgba(0,0,0,0.04)}
.ai-back{position:fixed;top:14px;left:14px;z-index:95;
width:36px;height:36px;border-radius:50%;
background:rgba(255,255,255,0.5);backdrop-filter:blur(20px);
-webkit-backdrop-filter:blur(20px);border:1px solid rgba(0,0,0,0.06);
display:flex;align-items:center;justify-content:center;
cursor:pointer;transition:all 0.15s}
.ai-back:active{transform:scale(0.88);background:rgba(255,255,255,0.7)}
.ai-back .ic{font-size:16px;color:rgba(0,0,0,0.3)}
.ai-nowifi{font-size:11px;color:rgba(180,60,60,0.5);font-weight:500;margin-top:10px}

/* === Settings === */
#settings{position:fixed;inset:0;z-index:90;
background:linear-gradient(160deg,rgba(245,240,248,0.98),rgba(235,240,250,0.98));
display:flex;flex-direction:column;align-items:center;
padding-top:60px;overflow-y:auto;
transition:opacity 0.35s ease,visibility 0.35s ease;opacity:0;visibility:hidden;pointer-events:none}
#settings.active{opacity:1;visibility:visible;pointer-events:auto}
.set-back{position:fixed;top:14px;left:14px;z-index:95;
width:36px;height:36px;border-radius:50%;
background:rgba(255,255,255,0.5);backdrop-filter:blur(20px);
-webkit-backdrop-filter:blur(20px);border:1px solid rgba(0,0,0,0.06);
display:flex;align-items:center;justify-content:center;
cursor:pointer;transition:all 0.15s}
.set-back:active{transform:scale(0.88);background:rgba(255,255,255,0.7)}
.set-back .ic{font-size:16px;color:rgba(0,0,0,0.3)}
.set-title{font-size:16px;font-weight:700;letter-spacing:4px;
color:rgba(0,0,0,0.2);text-transform:uppercase;margin-bottom:14px}
.set-tabs{display:flex;gap:8px;margin-bottom:20px}
.set-tab{padding:8px 20px;border-radius:20px;font-size:11px;font-weight:700;
letter-spacing:0.5px;color:rgba(0,0,0,0.25);
background:rgba(255,255,255,0.45);backdrop-filter:blur(16px);
-webkit-backdrop-filter:blur(16px);border:1.5px solid rgba(0,0,0,0.05);
cursor:pointer;-webkit-tap-highlight-color:transparent;transition:all 0.2s}
.set-tab:active{transform:scale(0.94)}
.set-tab.active{color:rgba(180,40,60,0.65);border-color:rgba(200,56,88,0.3);
background:rgba(200,56,88,0.06);box-shadow:0 2px 10px rgba(200,56,88,0.08)}
.set-panel{display:none;width:100%;max-width:360px;padding:0 24px}
.set-panel.active{display:block}
.set-section{margin-bottom:22px}
.set-label{font-size:11px;font-weight:700;letter-spacing:1px;
color:rgba(0,0,0,0.3);text-transform:uppercase;margin-bottom:8px}
.set-hint{font-size:9px;color:rgba(0,0,0,0.18);margin-bottom:10px;
letter-spacing:0.3px}
.set-select{width:100%;padding:11px 14px;border-radius:12px;
background:rgba(255,255,255,0.55);backdrop-filter:blur(20px) saturate(1.2);
-webkit-backdrop-filter:blur(20px) saturate(1.2);
border:1.5px solid rgba(0,0,0,0.06);box-shadow:0 2px 8px rgba(0,0,0,0.03);
font-size:12px;font-weight:600;color:rgba(0,0,0,0.4);
appearance:none;-webkit-appearance:none;
background-image:url("data:image/svg+xml,%3Csvg xmlns='http://www.w3.org/2000/svg' width='10' height='6'%3E%3Cpath d='M0 0l5 6 5-6z' fill='rgba(0,0,0,0.2)'/%3E%3C/svg%3E");
background-repeat:no-repeat;background-position:right 14px center;
cursor:pointer;outline:none;transition:all 0.15s}
.set-select:focus{border-color:rgba(200,56,88,0.3);
box-shadow:0 2px 14px rgba(200,56,88,0.08)}
.set-slider{width:100%;height:6px;border-radius:3px;
background:rgba(0,0,0,0.06);outline:none;
-webkit-appearance:none;appearance:none;cursor:pointer}
.set-slider::-webkit-slider-thumb{-webkit-appearance:none;
width:22px;height:22px;border-radius:50%;
background:rgba(255,255,255,0.9);border:2px solid rgba(200,56,88,0.35);
box-shadow:0 2px 8px rgba(0,0,0,0.1);cursor:pointer;transition:all 0.15s}
.set-slider::-webkit-slider-thumb:active{transform:scale(1.15);
border-color:rgba(200,56,88,0.5)}
.set-slider-labels{display:flex;justify-content:space-between;
align-items:center;margin-top:6px;font-size:8px;font-weight:600;
letter-spacing:0.3px;color:rgba(0,0,0,0.18)}
.set-slider-labels span:nth-child(2){font-size:10px;font-weight:700;
color:rgba(200,56,88,0.5);min-width:40px;text-align:center}

/* === WiFi Config === */
.wifi-conn-status{padding:12px 14px;border-radius:12px;margin-bottom:16px;
background:rgba(255,255,255,0.5);border:1.5px solid rgba(0,0,0,0.05);
box-shadow:0 2px 8px rgba(0,0,0,0.03)}
.wifi-conn-status.on{border-color:rgba(40,180,80,0.25);background:rgba(40,180,80,0.06)}
.wifi-conn-ssid{font-size:11px;font-weight:700;color:rgba(0,0,0,0.4)}
.wifi-conn-ip{font-size:9px;color:rgba(0,0,0,0.2);margin-top:2px}
.wifi-conn-off{font-size:11px;font-weight:600;color:rgba(0,0,0,0.2)}
.wifi-saved{margin-bottom:16px}
.wifi-saved-item{display:flex;align-items:center;justify-content:space-between;
padding:10px 14px;margin-bottom:8px;border-radius:12px;
background:rgba(255,255,255,0.55);backdrop-filter:blur(20px) saturate(1.2);
-webkit-backdrop-filter:blur(20px) saturate(1.2);
border:1.5px solid rgba(0,0,0,0.05);box-shadow:0 2px 8px rgba(0,0,0,0.03)}
.wifi-saved-item.connected{border-color:rgba(40,180,80,0.3);background:rgba(40,180,80,0.06)}
.wifi-saved-name{font-size:11px;font-weight:600;color:rgba(0,0,0,0.45);flex:1}
.wifi-saved-btns{display:flex;gap:6px}
.wifi-btn-sm{font-size:9px;padding:4px 10px;border-radius:8px;border:1px solid rgba(0,0,0,0.08);
background:rgba(255,255,255,0.6);color:rgba(0,0,0,0.35);font-weight:600;
cursor:pointer;-webkit-tap-highlight-color:transparent;transition:all 0.15s}
.wifi-btn-sm:active{transform:scale(0.92);background:rgba(255,255,255,0.8)}
.wifi-btn-sm.del{color:rgba(200,56,56,0.45);border-color:rgba(200,56,56,0.15)}
.wifi-scan-btn{display:block;width:100%;padding:11px;border-radius:12px;
background:rgba(255,255,255,0.55);backdrop-filter:blur(20px) saturate(1.2);
-webkit-backdrop-filter:blur(20px) saturate(1.2);
border:1.5px solid rgba(0,0,0,0.06);box-shadow:0 2px 8px rgba(0,0,0,0.03);
font-size:11px;font-weight:700;letter-spacing:1px;color:rgba(0,0,0,0.3);
text-transform:uppercase;cursor:pointer;-webkit-tap-highlight-color:transparent;
transition:all 0.15s;margin-bottom:12px}
.wifi-scan-btn:active{transform:scale(0.97);background:rgba(255,255,255,0.8)}
.wifi-scan-btn.scanning{opacity:0.5;pointer-events:none}
.wifi-list{margin-bottom:16px}
.wifi-item{display:flex;align-items:center;padding:10px 14px;margin-bottom:6px;
border-radius:12px;background:rgba(255,255,255,0.45);
border:1px solid rgba(0,0,0,0.04);cursor:pointer;
-webkit-tap-highlight-color:transparent;transition:all 0.15s}
.wifi-item:active{transform:scale(0.97);background:rgba(255,255,255,0.7)}
.wifi-item-ssid{font-size:11px;font-weight:600;color:rgba(0,0,0,0.4);flex:1}
.wifi-item-info{display:flex;align-items:center;gap:6px}
.wifi-lock{font-size:9px;color:rgba(0,0,0,0.2)}
.wifi-bars{display:flex;align-items:flex-end;gap:1px;height:12px}
.wifi-bars span{width:3px;border-radius:1px;background:rgba(0,0,0,0.12)}
.wifi-bars span.active{background:rgba(0,0,0,0.35)}
.wifi-bars span:nth-child(1){height:3px}
.wifi-bars span:nth-child(2){height:6px}
.wifi-bars span:nth-child(3){height:9px}
.wifi-bars span:nth-child(4){height:12px}
.wifi-modal{position:fixed;inset:0;z-index:100;display:flex;align-items:center;
justify-content:center;background:rgba(0,0,0,0.2);backdrop-filter:blur(8px);
-webkit-backdrop-filter:blur(8px);opacity:0;visibility:hidden;
transition:opacity 0.25s,visibility 0.25s;pointer-events:none}
.wifi-modal.active{opacity:1;visibility:visible;pointer-events:auto}
.wifi-modal-box{width:280px;padding:20px;border-radius:18px;
background:rgba(255,255,255,0.85);backdrop-filter:blur(30px) saturate(1.3);
-webkit-backdrop-filter:blur(30px) saturate(1.3);
border:1px solid rgba(0,0,0,0.06);box-shadow:0 8px 40px rgba(0,0,0,0.1)}
.wifi-modal-title{font-size:12px;font-weight:700;color:rgba(0,0,0,0.4);
letter-spacing:1px;margin-bottom:4px}
.wifi-modal-ssid{font-size:10px;color:rgba(0,0,0,0.25);margin-bottom:14px}
.wifi-modal-box{touch-action:auto;-webkit-user-select:text;user-select:text}
.wifi-modal input{width:100%;padding:10px 12px;border-radius:10px;
border:1.5px solid rgba(0,0,0,0.08);background:rgba(255,255,255,0.7);
font-size:16px;color:rgba(0,0,0,0.7);outline:none;box-sizing:border-box;
-webkit-appearance:none;margin-bottom:14px;
touch-action:auto;-webkit-user-select:text;user-select:text}
.wifi-modal input:focus{border-color:rgba(0,0,0,0.2)}
.wifi-modal-btns{display:flex;gap:8px}
.wifi-modal-btns button{flex:1;padding:10px;border-radius:10px;
font-size:11px;font-weight:700;letter-spacing:0.5px;
border:1.5px solid rgba(0,0,0,0.06);cursor:pointer;transition:all 0.15s}
.wifi-modal-btns button:active{transform:scale(0.95)}
.wifi-modal-btns .cancel{background:rgba(255,255,255,0.6);color:rgba(0,0,0,0.3)}
.wifi-modal-btns .save{background:rgba(40,130,220,0.1);color:rgba(40,130,220,0.7);
border-color:rgba(40,130,220,0.15)}
.wifi-status{font-size:9px;color:rgba(0,0,0,0.2);margin-top:4px;margin-bottom:8px;min-height:14px}
.wifi-none{font-size:10px;color:rgba(0,0,0,0.15);text-align:center;padding:12px 0}

@media(max-width:340px){.voice-grid{grid-template-columns:repeat(2,1fr)}}

/* === Control mode option cards === */
.ctrl-opt{padding:14px;border-radius:12px;border:1.5px solid rgba(0,0,0,0.06);
background:rgba(255,255,255,0.55);backdrop-filter:blur(20px) saturate(1.2);
-webkit-backdrop-filter:blur(20px) saturate(1.2);
box-shadow:0 2px 8px rgba(0,0,0,0.03);
cursor:pointer;-webkit-tap-highlight-color:transparent;transition:all 0.2s}
.ctrl-opt:active{transform:scale(0.97)}
.ctrl-opt.selected{border-color:rgba(200,56,88,0.4);background:rgba(200,56,88,0.06);
box-shadow:0 2px 10px rgba(200,56,88,0.08)}
.ctrl-opt-title{font-size:11px;font-weight:700;color:rgba(0,0,0,0.4);margin-bottom:4px}
.ctrl-opt.selected .ctrl-opt-title{color:rgba(180,40,60,0.65)}
.ctrl-opt-desc{font-size:9px;color:rgba(0,0,0,0.25);line-height:1.5}
</style>
</head><body>

<img id="stream" alt="">

<!-- Portrait warning -->
<div id="rotate"><div class="arrow">&#x21BB;</div><div>Rotate to landscape</div></div>

<!-- Main Menu -->
<div id="mainmenu">
  <img class="mm-logo" src="/apple-touch-icon.png" alt="PAWME">
  <div class="mm-sub">Smart Pet Companion</div>
  <div class="mm-wifi" id="mmWifi">
    <div class="mm-wifi-dot"></div>
    <div class="mm-wifi-txt" id="mmWifiTxt">No Wi-Fi</div>
  </div>
  <div class="mm-cards">
    <div class="mm-card active" id="mm-rc" onclick="enterRC()">
      <div class="mm-icon">&#x1F3AE;</div>
      <div class="mm-label">Remote Control</div>
    </div>
    <div class="mm-card active" id="mm-ai" onclick="enterAI()">
      <div class="mm-icon">&#x1F4AC;</div>
      <div class="mm-label">AI Mode</div>
    </div>
    <div class="mm-card active" id="mm-set" onclick="enterSettings()">
      <div class="mm-icon">&#x2699;&#xFE0F;</div>
      <div class="mm-label">Settings</div>
    </div>
  </div>
</div>

<!-- Status pill -->
<div id="hud">
  <span class="brand">PAWME</span><div class="dot" id="dot"></div><span id="st">...</span>
</div>

<!-- Right panel: Sensors -->
<div id="rpanel" class="gp">
  <div class="sr"><span class="sl">Ambient Temp:</span><span class="sv" id="ta">--</span><span class="su">&deg;C</span></div>
  <div class="sr"><span class="sl">Object Temp:</span><span class="sv" id="to">--</span><span class="su">&deg;C</span></div>
  <div class="sr"><span class="sl">Distance:</span><span class="sv" id="dist">--</span><span class="su">mm</span></div>
</div>

<!-- Left panel: Status -->
<div id="lpanel" class="gp">
  <div class="sr"><span class="sl">Batt</span><span class="sv" id="batt">--</span><span class="su">%</span></div>
  <div class="sr"><span class="sl">WiFi</span><div id="wfbars"><div class="bar b1"></div><div class="bar b2"></div><div class="bar b3"></div><div class="bar b4"></div></div></div>
</div>

<!-- Drive slider -->
<div id="slider">
  <div class="track"></div>
  <div class="center"></div>
  <div class="knob" id="sk"></div>
  <div class="lbl" id="sliderLbl">Drive</div>
</div>

<!-- Left buttons (below drive slider): Laser + Love -->
<div id="leftBtns">
  <div class="ab" id="laser" onclick="toggleLaser()"><div class="ic">&#9672;</div><div class="al">Laser</div></div>
  <div class="ab heart-btn" id="hbtn" onclick="sendHeart()"><div class="ic">&#x2764;</div><div class="al">Love</div></div>
</div>

<!-- Joystick -->
<div id="joy">
  <div class="base"></div>
  <div class="ring"></div>
  <div class="cross-h"></div>
  <div class="cross-v"></div>
  <div class="knob" id="jk"></div>
  <div class="lbl" id="joyLbl">Camera</div>
</div>

<!-- Right buttons (below joystick): Horn + Snap -->
<div id="rightBtns">
  <div class="ab" id="horn" onclick="honk()"><div class="ic">&#x266B;</div><div class="al">Horn</div></div>
  <div class="ab" id="snap" onclick="snapPhoto()"><div class="ic">&#128247;</div><div class="al">Snap</div></div>
</div>

<!-- Back button (RC → Menu) -->
<div id="backBtn" onclick="exitRC()"><div class="ic">&#x2190;</div><div class="al">Menu</div></div>

<!-- AI Mode overlay -->
<div id="aimode">
  <div class="ai-back" onclick="exitAI()"><div class="ic">&#x2190;</div></div>
  <div class="ai-title">AI Mode</div>
  <div class="ai-status" id="aiStatus">Tap the mic to talk</div>
  <div class="ai-mic" id="aiMic" onclick="aiToggle()"><div class="ic">&#x1F3A4;</div></div>
  <div class="ai-hint" id="aiHint">TAP TO TALK</div>
  <div class="ai-chat" id="aiChat"></div>
  <div class="ai-nowifi" id="aiNoWifi" style="display:none">&#x26A0; No WiFi — connect to internet for AI</div>
</div>

<!-- Settings overlay -->
<div id="settings">
  <div class="set-back" onclick="exitSettings()"><div class="ic">&#x2190;</div></div>
  <div class="set-title">Settings</div>
  <div class="set-tabs">
    <div class="set-tab active" id="tabVoice" onclick="switchTab('voice')">&#x1F916; AI Chat</div>
    <div class="set-tab" id="tabWifi" onclick="switchTab('wifi')">&#x1F4F6; Wi-Fi</div>
    <div class="set-tab" id="tabCtrl" onclick="switchTab('ctrl')">&#x1F579; Controls</div>
  </div>

  <!-- AI Chat Panel -->
  <div class="set-panel active" id="panelVoice">
    <div class="set-section">
      <div class="set-label">Voice</div>
      <select class="set-select" id="voiceSelect" onchange="pickVoice(this.value)">
        <option value="alloy">Alloy &mdash; Neutral, balanced</option>
        <option value="ash">Ash &mdash; Warm, conversational</option>
        <option value="coral">Coral &mdash; Friendly, upbeat</option>
        <option value="echo">Echo &mdash; Smooth, deep</option>
        <option value="fable">Fable &mdash; British, storytelling</option>
        <option value="onyx">Onyx &mdash; Deep, authoritative</option>
        <option value="nova">Nova &mdash; Warm, female</option>
        <option value="sage">Sage &mdash; Calm, thoughtful</option>
        <option value="shimmer">Shimmer &mdash; Soft, gentle</option>
      </select>
    </div>
    <div class="set-section">
      <div class="set-label">Snap Sensitivity</div>
      <div class="set-hint">How loud a snap must be to trigger AI chat</div>
      <input type="range" class="set-slider" id="snapSlider" min="5000" max="30000" step="1000" value="15000" oninput="updateSnapVal(this.value)" onchange="saveSnapThreshold(this.value)">
      <div class="set-slider-labels">
        <span>Sensitive</span><span id="snapVal">15000</span><span>Less sensitive</span>
      </div>
    </div>
    <div class="set-section">
      <div class="set-label">Motor Sound</div>
      <div class="set-hint">FM synth engine sound while driving</div>
      <div style="display:flex;align-items:center;gap:10px;margin-top:8px">
        <label style="position:relative;width:44px;height:24px;display:inline-block">
          <input type="checkbox" id="soundToggle" checked onchange="toggleSoundSetting(this.checked)" style="opacity:0;width:0;height:0">
          <span style="position:absolute;inset:0;background:rgba(0,0,0,0.15);border-radius:24px;transition:0.3s;cursor:pointer"></span>
          <span style="position:absolute;top:2px;left:2px;width:20px;height:20px;background:white;border-radius:50%;transition:0.3s;box-shadow:0 1px 3px rgba(0,0,0,0.2)"></span>
        </label>
        <span id="soundLabel" style="font-size:13px;color:rgba(0,0,0,0.5)">On</span>
      </div>
    </div>
  </div>

  <!-- Controls Panel -->
  <div class="set-panel" id="panelCtrl">
    <div class="set-section">
      <div class="set-label">Control Layout</div>
      <div class="set-hint">Choose how the joystick and slider are mapped</div>
      <div style="display:flex;flex-direction:column;gap:10px;margin-top:8px">
        <div class="ctrl-opt" id="ctrlOptClassic" onclick="setCtrlMode('classic')">
          <div class="ctrl-opt-title">Classic</div>
          <div class="ctrl-opt-desc">Left slider: Drive forward / back<br>Right joystick: Turn (X) + Head tilt (Y)</div>
        </div>
        <div class="ctrl-opt" id="ctrlOptDrive" onclick="setCtrlMode('drive')">
          <div class="ctrl-opt-title">Drive</div>
          <div class="ctrl-opt-desc">Left slider: Head tilt<br>Right joystick: Drive forward / back (Y) + Turn (X)</div>
        </div>
      </div>
    </div>
  </div>

  <!-- Wi-Fi Panel -->
  <div class="set-panel" id="panelWifi">
    <div class="wifi-conn-status" id="wifiConnStatus">
      <div class="wifi-conn-off">Not connected</div>
    </div>
    <div class="wifi-status" id="wifiStatus"></div>
    <div class="wifi-saved" id="wifiSaved"></div>
    <button class="wifi-scan-btn" id="wifiScanBtn" onclick="scanWifi()">Scan for Networks</button>
    <div class="wifi-list" id="wifiList"></div>
  </div>
</div>

<!-- WiFi Password Modal -->
<div class="wifi-modal" id="wifiModal">
  <div class="wifi-modal-box">
    <div class="wifi-modal-title">Connect to Network</div>
    <div class="wifi-modal-ssid" id="wifiModalSSID"></div>
    <input type="text" id="wifiPassInput" placeholder="Enter password" autocomplete="off" autocorrect="off" autocapitalize="off" spellcheck="false">
    <div class="wifi-modal-btns">
      <button class="cancel" onclick="closeWifiModal()">Cancel</button>
      <button class="save" onclick="saveWifi()">Save &amp; Connect</button>
    </div>
  </div>
</div>

<script>
(function(){
  // Haptic + visual feedback helper
  // navigator.vibrate() needs HTTPS (won't work on HTTP ESP32 AP)
  // So we also apply a visual pulse as reliable fallback
  function vib(ms,el){
    try{navigator.vibrate(ms);}catch(e){}
    if(el){el.classList.remove('tapfx');void el.offsetWidth;el.classList.add('tapfx');
      setTimeout(function(){el.classList.remove('tapfx');},200);}
  }

  // ---- Main Menu ----
  var menuEl=document.getElementById('mainmenu');
  var mmWifiEl=document.getElementById('mmWifi');
  var mmWifiTxt=document.getElementById('mmWifiTxt');
  function updateMenuWifi(){
    var x=new XMLHttpRequest();
    x.onreadystatechange=function(){
      if(x.readyState===4&&x.status===200){
        try{
          var j=JSON.parse(x.responseText);
          if(j.sta&&j.ip){
            var ssid='';
            for(var i=0;i<j.networks.length;i++){
              if(j.networks[i].connected){ssid=j.networks[i].ssid;break;}
            }
            mmWifiEl.className='mm-wifi on';
            mmWifiTxt.textContent=ssid||'Connected';
          }else{
            mmWifiEl.className='mm-wifi';
            mmWifiTxt.textContent='No Wi-Fi';
          }
        }catch(e){}
      }
    };
    x.open('GET','/wifi_saved',true);x.send();
  }
  updateMenuWifi();

  var rcPingInterval=null;
  var streamActive=false;  // gate all stream reconnection behind this flag
  window.enterRC=function(){
    vib(25,document.getElementById('mm-rc'));
    var xm=new XMLHttpRequest();xm.open('GET','/mode?m=rc',true);xm.send();
    menuEl.classList.add('hidden');
    document.body.classList.add('rc-mode');
    streamActive=true;
    // Restart stream server to clear stale sockets, then connect
    var xs=new XMLHttpRequest();
    xs.open('GET','/stream_restart',true);
    xs.onloadend=function(){setTimeout(connectStream,300);};
    xs.send();
    // Start heartbeat ping every 3 seconds
    if(rcPingInterval) clearInterval(rcPingInterval);
    rcPingInterval=setInterval(function(){
      var xp=new XMLHttpRequest();xp.open('GET','/rc_ping',true);xp.send();
    },3000);
  };
  window.exitRC=function(){
    vib(25,document.getElementById('backBtn'));
    // Stop stream FIRST — prevent zombie reconnect loop
    streamActive=false;
    img.src='about:blank';  // use about:blank instead of '' to avoid onerror
    lastFrameTime=0;
    // Stop heartbeat
    if(rcPingInterval){clearInterval(rcPingInterval);rcPingInterval=null;}
    document.body.classList.remove('rc-mode');
    menuEl.classList.remove('hidden');
    updateMenuWifi();
    driveVal=0;turnVal=0;tiltVal=0;
    sliderEnd();joyEnd();
    var x=new XMLHttpRequest();
    x.open('GET','/control?d=0&t=0&s=50',true);x.send();
    if(laserBtn.classList.contains('on')){
      laserBtn.classList.remove('on');
      var xl=new XMLHttpRequest();xl.open('GET','/laser?s=0',true);xl.send();
    }
    var xm=new XMLHttpRequest();xm.open('GET','/mode?m=ai',true);xm.send();
  };

  // ---- AI Mode ----
  var aiEl=document.getElementById('aimode');
  var aiMicEl=document.getElementById('aiMic');
  var aiStatusEl=document.getElementById('aiStatus');
  var aiHintEl=document.getElementById('aiHint');
  var aiChatEl=document.getElementById('aiChat');
  var aiNoWifiEl=document.getElementById('aiNoWifi');
  var aiPolling=null;
  var aiIsRecording=false;

  window.enterAI=function(){
    vib(25,document.getElementById('mm-ai'));
    menuEl.classList.add('hidden');
    aiEl.classList.add('active');
    // Start polling AI status
    aiPolling=setInterval(pollAIStatus,600);
    // Check WiFi status immediately
    pollAIStatus();
  };
  window.exitAI=function(){
    vib(25);
    aiEl.classList.remove('active');
    menuEl.classList.remove('hidden');
    updateMenuWifi();
    if(aiPolling){clearInterval(aiPolling);aiPolling=null;}
    // If recording, stop it
    if(aiIsRecording){
      var x=new XMLHttpRequest();
      x.open('GET','/ai_record?state=stop',true);x.send();
      aiIsRecording=false;
    }
  };
  window.aiToggle=function(){
    if(aiMicEl.classList.contains('busy'))return;
    vib(30,aiMicEl);
    if(!aiIsRecording){
      // Start recording
      aiIsRecording=true;
      aiMicEl.classList.add('rec');
      aiHintEl.innerText='TAP TO STOP';
      aiStatusEl.innerText='Listening...';
      aiStatusEl.className='ai-status recording';
      var x=new XMLHttpRequest();
      x.open('GET','/ai_record?state=start',true);x.send();
    }else{
      // Stop recording
      aiIsRecording=false;
      aiMicEl.classList.remove('rec');
      aiMicEl.classList.add('busy');
      aiHintEl.innerText='PROCESSING...';
      aiStatusEl.innerText='Thinking...';
      aiStatusEl.className='ai-status processing';
      var x=new XMLHttpRequest();
      x.open('GET','/ai_record?state=stop',true);x.send();
    }
  };
  function pollAIStatus(){
    var x=new XMLHttpRequest();
    x.onreadystatechange=function(){
      if(x.readyState===4&&x.status===200){
        try{
          var j=JSON.parse(x.responseText);
          // WiFi check
          if(!j.wifi){aiNoWifiEl.style.display='block';aiMicEl.classList.add('busy');}
          else{aiNoWifiEl.style.display='none';}
          // State updates
          if(j.state==='idle'){
            aiMicEl.classList.remove('rec','busy');
            if(aiIsRecording){aiIsRecording=false;}
            aiHintEl.innerText='TAP TO TALK';
            if(aiStatusEl.className.indexOf('recording')<0||j.reply){
              aiStatusEl.innerText=j.reply?'Done!':'Tap the mic to talk';
              aiStatusEl.className='ai-status';
            }
          }else if(j.state==='recording'){
            aiStatusEl.innerText='Listening...';
            aiStatusEl.className='ai-status recording';
          }else if(j.state==='processing'){
            aiMicEl.classList.remove('rec');
            aiMicEl.classList.add('busy');
            aiHintEl.innerText='PROCESSING...';
            aiStatusEl.innerText='Thinking...';
            aiStatusEl.className='ai-status processing';
          }else if(j.state==='speaking'){
            aiMicEl.classList.add('busy');
            aiHintEl.innerText='SPEAKING...';
            aiStatusEl.innerText='Speaking...';
            aiStatusEl.className='ai-status speaking';
          }
          // Update chat if we have new reply
          if(j.user&&j.reply&&j.state==='idle'){
            updateChat(j.user,j.reply);
          }
        }catch(e){}
      }
    };
    x.open('GET','/ai_status',true);x.send();
  }
  var lastShownReply='';
  function updateChat(userTxt,botTxt){
    if(botTxt===lastShownReply)return;
    lastShownReply=botTxt;
    var uBub=document.createElement('div');
    uBub.className='ai-bubble user';
    uBub.innerText=userTxt;
    aiChatEl.appendChild(uBub);
    var bBub=document.createElement('div');
    bBub.className='ai-bubble bot';
    bBub.innerText=botTxt;
    aiChatEl.appendChild(bBub);
    aiChatEl.scrollTop=aiChatEl.scrollHeight;
  }

  // Stream + reconnect watchdog
  var h=location.hostname;
  var img=document.getElementById('stream');
  var dot=document.getElementById('dot');
  var stEl=document.getElementById('st');
  var streamUrl='http://'+h+':81/stream';
  var lastFrameTime=0;
  var reconnTimer=null;
  function connectStream(){
    img.src=streamUrl+'?t='+Date.now();
  }
  img.onload=function(){
    dot.style.background='#00e676';stEl.innerText='Live';
    lastFrameTime=Date.now();
  };
  img.onerror=function(){
    if(!streamActive) return;  // don't reconnect if not in RC mode
    dot.style.background='#e94560';stEl.innerText='Reconnecting...';
    setTimeout(function(){if(streamActive)connectStream();},2000);
  };
  // connectStream() is called from enterRC() — no auto-start on menu
  // Watchdog: if no new frame in 5s, reconnect
  setInterval(function(){
    if(!streamActive) return;
    if(lastFrameTime>0&&(Date.now()-lastFrameTime>5000)){
      dot.style.background='#ff9800';stEl.innerText='Reconnecting...';
      lastFrameTime=Date.now();
      connectStream();
    }
  },3000);

  // Control state
  var driveVal=0;  // -1 to 1 (up=fwd)
  var turnVal=0;   // -1 to 1 (right=positive)
  var tiltVal=0;   // -1 to 1 (up=positive)
  var ctrlMode=localStorage.getItem('ctrlMode')||'classic';
  var sliderTid=null;
  var joyTid=null;
  // Apply persisted control mode labels immediately
  if(ctrlMode==='drive'){
    document.getElementById('sliderLbl').textContent='Tilt';
    document.getElementById('joyLbl').textContent='Drive';
  }

  // Elements
  var sl=document.getElementById('slider');
  var sk=document.getElementById('sk');
  var jy=document.getElementById('joy');
  var jk=document.getElementById('jk');

  // ---- Left slider (drive) — relative origin ----
  var slRect,slMaxD,slOriginY,slKnobOriginY;

  function sliderStart(touch){
    vib(15,sk);
    slRect=sl.getBoundingClientRect();
    slOriginY=touch.clientY;  // wherever thumb lands = zero point for control
    slMaxD=slRect.height*0.42;
    sk.classList.add('on');
    // Knob stays at center — no movement yet
  }
  function sliderMove(touch){
    var dy=touch.clientY-slOriginY;  // relative to initial touch
    dy=Math.max(-slMaxD,Math.min(slMaxD,dy));
    if(ctrlMode==='drive'){tiltVal=-dy/slMaxD;}else{driveVal=-dy/slMaxD;}
    // Knob moves from center by drag amount
    sk.style.top='calc(50% + '+dy+'px)';
  }
  function sliderEnd(){
    if(ctrlMode==='drive'){tiltVal=0;}else{driveVal=0;}
    sk.style.top='50%';
    sk.classList.remove('on');
  }

  // ---- Right joystick (turn + tilt) — relative origin ----
  var jyRect,jyMaxR,joyOriginX,joyOriginY,joyKnobOX,joyKnobOY;

  function joyStart(touch){
    vib(15,jk);
    jyRect=jy.getBoundingClientRect();
    joyOriginX=touch.clientX;  // wherever thumb lands = zero point for control
    joyOriginY=touch.clientY;
    jyMaxR=jyRect.width*0.37;
    jk.classList.add('on');
    // Knob stays at center — no movement yet
  }
  function joyMove(touch){
    // Control values are relative to initial touch point
    var dx=touch.clientX-joyOriginX;
    var dy=touch.clientY-joyOriginY;
    var dist=Math.sqrt(dx*dx+dy*dy);
    if(dist>jyMaxR){dx=dx*jyMaxR/dist;dy=dy*jyMaxR/dist;}
    turnVal=dx/jyMaxR;
    if(ctrlMode==='drive'){driveVal=-dy/jyMaxR;}else{tiltVal=-dy/jyMaxR;}
    // Knob moves from center by drag amount
    jk.style.left='calc(50% + '+dx+'px)';
    jk.style.top='calc(50% + '+dy+'px)';
  }
  function joyEnd(){
    turnVal=0;
    if(ctrlMode==='drive'){driveVal=0;}else{tiltVal=0;}
    jk.style.left='50%';
    jk.style.top='50%';
    jk.classList.remove('on');
  }

  // ---- Multi-touch handling ----
  function isInEl(el,touch){
    var r=el.getBoundingClientRect();
    return touch.clientX>=r.left&&touch.clientX<=r.right&&touch.clientY>=r.top&&touch.clientY<=r.bottom;
  }

  document.addEventListener('touchstart',function(e){
    if(!document.body.classList.contains('rc-mode'))return;
    e.preventDefault();
    for(var i=0;i<e.changedTouches.length;i++){
      var t=e.changedTouches[i];
      if(sliderTid===null&&isInEl(sl,t)){sliderTid=t.identifier;sliderStart(t);}
      else if(joyTid===null&&isInEl(jy,t)){joyTid=t.identifier;joyStart(t);}
    }
  },{passive:false});

  document.addEventListener('touchmove',function(e){
    if(!document.body.classList.contains('rc-mode'))return;
    e.preventDefault();
    for(var i=0;i<e.changedTouches.length;i++){
      var t=e.changedTouches[i];
      if(t.identifier===sliderTid)sliderMove(t);
      else if(t.identifier===joyTid)joyMove(t);
    }
  },{passive:false});

  document.addEventListener('touchend',function(e){
    for(var i=0;i<e.changedTouches.length;i++){
      var t=e.changedTouches[i];
      if(t.identifier===sliderTid){sliderTid=null;sliderEnd();}
      else if(t.identifier===joyTid){joyTid=null;joyEnd();}
    }
  });

  document.addEventListener('touchcancel',function(e){
    for(var i=0;i<e.changedTouches.length;i++){
      var t=e.changedTouches[i];
      if(t.identifier===sliderTid){sliderTid=null;sliderEnd();}
      else if(t.identifier===joyTid){joyTid=null;joyEnd();}
    }
  });

  // ---- Mouse fallback (desktop testing) ----
  var mouseTarget=null;
  sl.addEventListener('mousedown',function(e){e.preventDefault();mouseTarget='slider';
    sliderStart({clientX:e.clientX,clientY:e.clientY});});
  jy.addEventListener('mousedown',function(e){e.preventDefault();mouseTarget='joy';
    joyStart({clientX:e.clientX,clientY:e.clientY});});
  document.addEventListener('mousemove',function(e){
    if(mouseTarget==='slider')sliderMove({clientX:e.clientX,clientY:e.clientY});
    else if(mouseTarget==='joy')joyMove({clientX:e.clientX,clientY:e.clientY});
  });
  document.addEventListener('mouseup',function(){
    if(mouseTarget==='slider')sliderEnd();
    else if(mouseTarget==='joy')joyEnd();
    mouseTarget=null;
  });

  // ---- Keyboard (WASD) for desktop ----
  var keys={};
  document.addEventListener('keydown',function(e){
    if(!keys[e.key]){
      keys[e.key]=true;
      if(e.key==='w'||e.key==='ArrowUp')driveVal=1;
      if(e.key==='s'||e.key==='ArrowDown')driveVal=-1;
      if(e.key==='a'||e.key==='ArrowLeft')turnVal=-1;
      if(e.key==='d'||e.key==='ArrowRight')turnVal=1;
      e.preventDefault();
    }
  });
  document.addEventListener('keyup',function(e){
    delete keys[e.key];
    if(e.key==='w'||e.key==='s'||e.key==='ArrowUp'||e.key==='ArrowDown')driveVal=0;
    if(e.key==='a'||e.key==='d'||e.key==='ArrowLeft'||e.key==='ArrowRight')turnVal=0;
    e.preventDefault();
  });

  // ---- Send control updates every 100ms ----
  var lastD=0,lastT=0,lastS=50;
  setInterval(function(){
    var d=Math.round(driveVal*255);
    var t=Math.round(turnVal*255);
    var s=Math.round(50-tiltVal*50);  // 0=top, 50=center, 100=bottom
    if(d!==lastD||t!==lastT||s!==lastS){
      lastD=d;lastT=t;lastS=s;
      var x=new XMLHttpRequest();
      x.open('GET','/control?d='+d+'&t='+t+'&s='+s,true);
      x.send();
    }
  },100);

  // ---- Laser toggle ----
  var laserBtn=document.getElementById('laser');
  window.toggleLaser=function(){
    vib(25,laserBtn);
    var on=!laserBtn.classList.contains('on');
    var x=new XMLHttpRequest();
    x.open('GET','/laser?s='+(on?1:0),true);
    x.onreadystatechange=function(){
      if(x.readyState===4&&x.status===200){
        laserBtn.classList.toggle('on',on);
      }
    };
    x.send();
  };
  // Prevent laser button from triggering slider/joystick touch
  laserBtn.addEventListener('touchstart',function(e){e.stopPropagation();},{passive:false});
  laserBtn.addEventListener('touchend',function(e){e.stopPropagation();},{passive:false});

  // ---- Horn ----
  var hornBtn=document.getElementById('horn');
  window.honk=function(){
    vib(30,hornBtn);
    var x=new XMLHttpRequest();
    x.open('GET','/horn',true);
    x.send();
  };
  hornBtn.addEventListener('touchstart',function(e){e.stopPropagation();},{passive:false});
  hornBtn.addEventListener('touchend',function(e){e.stopPropagation();},{passive:false});

  // ---- Heart button ----
  var heartBtnEl=document.getElementById('hbtn');
  window.sendHeart=function(){
    vib(40,heartBtnEl);
    heartBtnEl.classList.add('pulse');
    setTimeout(function(){heartBtnEl.classList.remove('pulse');},4000);
    var x=new XMLHttpRequest();
    x.open('GET','/heart',true);
    x.send();
  };
  heartBtnEl.addEventListener('touchstart',function(e){e.stopPropagation();},{passive:false});
  heartBtnEl.addEventListener('touchend',function(e){e.stopPropagation();},{passive:false});

  // ---- Snap photo (server-side capture + stream refresh) ----
  var snapBtn=document.getElementById('snap');
  var snapBusy=false;
  function refreshStream(){
    img.src='http://'+h+':81/stream?t='+Date.now();
  }
  window.snapPhoto=function(){
    if(snapBusy)return;
    vib(25,snapBtn);
    snapBusy=true;
    snapBtn.classList.add('flash');
    setTimeout(function(){snapBtn.classList.remove('flash');},150);
    var x=new XMLHttpRequest();
    x.open('GET','/snap',true);
    x.responseType='blob';
    x.onload=function(){
      if(x.status===200&&x.response&&x.response.size>0){
        var url=URL.createObjectURL(x.response);
        var a=document.createElement('a');
        a.href=url;
        var d=new Date();
        a.download='PAWME_'+d.getFullYear()+
          ('0'+(d.getMonth()+1)).slice(-2)+
          ('0'+d.getDate()).slice(-2)+'_'+
          ('0'+d.getHours()).slice(-2)+
          ('0'+d.getMinutes()).slice(-2)+
          ('0'+d.getSeconds()).slice(-2)+'.jpg';
        document.body.appendChild(a);
        a.click();
        document.body.removeChild(a);
        setTimeout(function(){URL.revokeObjectURL(url);},1000);
      }
      snapBusy=false;
      setTimeout(refreshStream,300);
    };
    x.onerror=function(){snapBusy=false;setTimeout(refreshStream,300);};
    x.timeout=3000;
    x.ontimeout=function(){snapBusy=false;setTimeout(refreshStream,300);};
    x.send();
  };
  snapBtn.addEventListener('touchstart',function(e){e.stopPropagation();},{passive:false});
  snapBtn.addEventListener('touchend',function(e){e.stopPropagation();},{passive:false});

  // ---- Button containers: prevent joystick/slider interference ----
  var leftBtnsEl=document.getElementById('leftBtns');
  leftBtnsEl.addEventListener('touchstart',function(e){e.stopPropagation();},{passive:false});
  leftBtnsEl.addEventListener('touchend',function(e){e.stopPropagation();},{passive:false});
  var rightBtnsEl=document.getElementById('rightBtns');
  rightBtnsEl.addEventListener('touchstart',function(e){e.stopPropagation();},{passive:false});
  rightBtnsEl.addEventListener('touchend',function(e){e.stopPropagation();},{passive:false});

  // ---- Back button ----
  var backBtnEl=document.getElementById('backBtn');
  backBtnEl.addEventListener('touchstart',function(e){e.stopPropagation();},{passive:false});
  backBtnEl.addEventListener('touchend',function(e){e.stopPropagation();},{passive:false});

  // ---- WiFi modal: allow touch/input (prevent global handlers from blocking) ----
  var wifiModalEl=document.getElementById('wifiModal');
  wifiModalEl.addEventListener('touchstart',function(e){e.stopPropagation();},{passive:false});
  wifiModalEl.addEventListener('touchmove',function(e){e.stopPropagation();},{passive:false});
  wifiModalEl.addEventListener('touchend',function(e){e.stopPropagation();},{passive:false});

  // ---- Poll sensors every 1s ----
  var taEl=document.getElementById('ta');
  var toEl=document.getElementById('to');
  var distEl=document.getElementById('dist');
  var battEl=document.getElementById('batt');
  var wfBars=document.getElementById('wfbars').children;
  function updateWifiBars(rssiStr){
    var rssi=parseInt(rssiStr,10);
    var lvl=0;
    if(!isNaN(rssi)){
      if(rssi>-50)lvl=4;
      else if(rssi>-60)lvl=3;
      else if(rssi>-70)lvl=2;
      else if(rssi>-80)lvl=1;
      else lvl=0;
    }
    for(var i=0;i<4;i++){
      if(i<lvl)wfBars[i].classList.add('on');
      else wfBars[i].classList.remove('on');
    }
  }
  function fetchSensors(){
    var x=new XMLHttpRequest();
    x.onreadystatechange=function(){
      if(x.readyState===4&&x.status===200){
        try{var j=JSON.parse(x.responseText);
          taEl.innerText=j.a;toEl.innerText=j.o;
          distEl.innerText=j.d;battEl.innerText=j.b;
          updateWifiBars(j.r);
        }catch(e){}
      }
    };
    x.open('GET','/temp',true);
    x.send();
  }
  fetchSensors();
  setInterval(fetchSensors,1000);

  // ========== Settings ==========
  var settingsEl=document.getElementById('settings');
  var voiceSelect=document.getElementById('voiceSelect');
  var snapSlider=document.getElementById('snapSlider');
  var snapValEl=document.getElementById('snapVal');
  var tabVoice=document.getElementById('tabVoice');
  var tabWifi=document.getElementById('tabWifi');
  var tabCtrl=document.getElementById('tabCtrl');
  var panelVoice=document.getElementById('panelVoice');
  var panelWifi=document.getElementById('panelWifi');
  var panelCtrl=document.getElementById('panelCtrl');
  var wifiConnStatus=document.getElementById('wifiConnStatus');

  window.switchTab=function(tab){
    tabVoice.classList.remove('active');tabWifi.classList.remove('active');tabCtrl.classList.remove('active');
    panelVoice.classList.remove('active');panelWifi.classList.remove('active');panelCtrl.classList.remove('active');
    if(tab==='voice'){tabVoice.classList.add('active');panelVoice.classList.add('active');}
    else if(tab==='ctrl'){tabCtrl.classList.add('active');panelCtrl.classList.add('active');updateCtrlOptions();}
    else{tabWifi.classList.add('active');panelWifi.classList.add('active');loadSavedWifi();}
    vib(15);
  };

  window.enterSettings=function(){
    vib(25,document.getElementById('mm-set'));
    menuEl.classList.add('hidden');
    settingsEl.classList.add('active');
    switchTab('voice');
    // Fetch current settings and populate controls
    var x=new XMLHttpRequest();
    x.onreadystatechange=function(){
      if(x.readyState===4&&x.status===200){
        try{
          var j=JSON.parse(x.responseText);
          voiceSelect.value=j.voice;
          snapSlider.value=j.threshold;
          snapValEl.textContent=j.threshold;
        }catch(e){}
      }
    };
    x.open('GET','/settings_get',true);x.send();
  };

  window.exitSettings=function(){
    vib(25);
    settingsEl.classList.remove('active');
    menuEl.classList.remove('hidden');
    updateMenuWifi();
  };

  window.pickVoice=function(v){
    vib(15);
    var x=new XMLHttpRequest();
    x.open('GET','/settings_set?voice='+v,true);x.send();
  };

  window.updateSnapVal=function(val){
    snapValEl.textContent=val;
  };

  window.saveSnapThreshold=function(val){
    vib(15);
    var x=new XMLHttpRequest();
    x.open('GET','/settings_set?threshold='+val,true);x.send();
  };

  window.toggleSoundSetting=function(on){
    vib(15);
    var x=new XMLHttpRequest();
    x.open('GET','/sound?enable='+(on?1:0),true);x.send();
    document.getElementById('soundLabel').textContent=on?'On':'Off';
    // Style the toggle switch
    var cb=document.getElementById('soundToggle');
    var track=cb.nextElementSibling;
    var thumb=track.nextElementSibling;
    track.style.background=on?'#e94560':'rgba(0,0,0,0.15)';
    thumb.style.left=on?'22px':'2px';
  };

  function updateCtrlOptions(){
    document.getElementById('ctrlOptClassic').classList.toggle('selected',ctrlMode==='classic');
    document.getElementById('ctrlOptDrive').classList.toggle('selected',ctrlMode==='drive');
  }

  window.setCtrlMode=function(mode){
    vib(15);
    ctrlMode=mode;
    localStorage.setItem('ctrlMode',mode);
    driveVal=0;turnVal=0;tiltVal=0;
    document.getElementById('sliderLbl').textContent=mode==='drive'?'Tilt':'Drive';
    document.getElementById('joyLbl').textContent=mode==='drive'?'Drive':'Camera';
    updateCtrlOptions();
  };

  // ========== WiFi Configuration ==========
  var wifiScanBtn=document.getElementById('wifiScanBtn');
  var wifiList=document.getElementById('wifiList');
  var wifiSaved=document.getElementById('wifiSaved');
  var wifiStatusEl=document.getElementById('wifiStatus');
  var wifiModal=document.getElementById('wifiModal');
  var wifiModalSSID=document.getElementById('wifiModalSSID');
  var wifiPassInput=document.getElementById('wifiPassInput');
  var pendingSSID='';

  function updateConnStatus(j){
    if(j.sta&&j.ip){
      var connSSID='';
      for(var i=0;i<j.networks.length;i++){
        if(j.networks[i].connected){connSSID=j.networks[i].ssid;break;}
      }
      wifiConnStatus.className='wifi-conn-status on';
      wifiConnStatus.innerHTML='<div class="wifi-conn-ssid">&#x2713; Connected to '+connSSID+'</div>'
        +'<div class="wifi-conn-ip">IP: '+j.ip+'</div>';
    }else{
      wifiConnStatus.className='wifi-conn-status';
      wifiConnStatus.innerHTML='<div class="wifi-conn-off">Not connected to any network</div>';
    }
  }

  function rssiToBars(rssi){
    if(rssi>=-50)return 4;
    if(rssi>=-65)return 3;
    if(rssi>=-75)return 2;
    return 1;
  }

  function barsHTML(rssi){
    var n=rssiToBars(rssi);
    var h='<div class="wifi-bars">';
    for(var i=1;i<=4;i++){
      h+='<span'+(i<=n?' class="active"':'')+' ></span>';
    }
    return h+'</div>';
  }

  window.scanWifi=function(){
    vib(15,wifiScanBtn);
    wifiScanBtn.textContent='Scanning...';
    wifiScanBtn.classList.add('scanning');
    wifiList.innerHTML='';
    var x=new XMLHttpRequest();
    x.onreadystatechange=function(){
      if(x.readyState===4){
        wifiScanBtn.textContent='Scan for Networks';
        wifiScanBtn.classList.remove('scanning');
        if(x.status===200){
          try{
            var nets=JSON.parse(x.responseText);
            var seen={},unique=[];
            for(var i=0;i<nets.length;i++){
              var n=nets[i];
              if(!n.ssid||n.ssid==='')continue;
              if(!seen[n.ssid]||n.rssi>seen[n.ssid].rssi) seen[n.ssid]=n;
            }
            for(var s in seen) unique.push(seen[s]);
            unique.sort(function(a,b){return b.rssi-a.rssi;});
            var h='';
            for(var i=0;i<unique.length;i++){
              var n=unique[i];
              h+='<div class="wifi-item" onclick="showWifiPassword(\''+n.ssid.replace(/'/g,"\\'")+'\')">';
              h+='<div class="wifi-item-ssid">'+n.ssid+'</div>';
              h+='<div class="wifi-item-info">';
              if(n.enc!=='Open') h+='<div class="wifi-lock">&#x1F512;</div>';
              h+=barsHTML(n.rssi);
              h+='</div></div>';
            }
            if(unique.length===0) h='<div class="wifi-none">No networks found</div>';
            wifiList.innerHTML=h;
          }catch(e){wifiList.innerHTML='<div class="wifi-none">Scan error</div>';}
        }
      }
    };
    x.open('GET','/wifi_scan',true);x.send();
  };

  window.showWifiPassword=function(ssid){
    // Use native prompt — immune to CSS/touch issues on iOS
    var pass=prompt('Password for "'+ssid+'"');
    if(pass===null)return;  // user cancelled
    wifiStatusEl.textContent='Saving & connecting to '+ssid+'...';
    var x=new XMLHttpRequest();
    x.onreadystatechange=function(){
      if(x.readyState===4&&x.status===200){
        try{
          var j=JSON.parse(x.responseText);
          if(j.ok){ connectAfterSave(ssid); }
          else{ wifiStatusEl.textContent='Error: '+(j.err||'save failed'); }
        }catch(e){wifiStatusEl.textContent='Save error';}
        loadSavedWifi();
      }
    };
    x.open('GET','/wifi_save?ssid='+encodeURIComponent(ssid)+'&pass='+encodeURIComponent(pass),true);
    x.send();
  };

  function connectAfterSave(ssid){
    var x=new XMLHttpRequest();
    x.onreadystatechange=function(){
      if(x.readyState===4&&x.status===200){
        try{
          var j=JSON.parse(x.responseText);
          for(var i=0;i<j.networks.length;i++){
            if(j.networks[i].ssid===ssid){ connectWifi(i); return; }
          }
        }catch(e){}
      }
    };
    x.open('GET','/wifi_saved',true);x.send();
  }

  window.deleteWifi=function(idx){
    wifiStatusEl.textContent='Deleting...';
    var x=new XMLHttpRequest();
    x.onreadystatechange=function(){
      if(x.readyState===4){loadSavedWifi();wifiStatusEl.textContent='';}
    };
    x.open('GET','/wifi_delete?idx='+idx,true);x.send();
  };

  window.connectWifi=function(idx){
    wifiStatusEl.textContent='Connecting...';
    var x=new XMLHttpRequest();
    x.timeout=15000;
    x.onreadystatechange=function(){
      if(x.readyState===4){
        if(x.status===200){
          try{
            var j=JSON.parse(x.responseText);
            wifiStatusEl.textContent=j.ok?'Connected!':'Connection failed';
          }catch(e){wifiStatusEl.textContent='Error';}
        }else{ wifiStatusEl.textContent='Connection timed out'; }
        setTimeout(function(){wifiStatusEl.textContent='';},3000);
        loadSavedWifi();
      }
    };
    x.open('GET','/wifi_connect?idx='+idx,true);x.send();
  };

  function loadSavedWifi(){
    var x=new XMLHttpRequest();
    x.onreadystatechange=function(){
      if(x.readyState===4&&x.status===200){
        try{
          var j=JSON.parse(x.responseText);
          // Update connection status banner
          updateConnStatus(j);
          // Update saved networks list
          var h='';
          if(j.networks.length===0){
            h='<div class="wifi-none">No saved networks</div>';
          }
          for(var i=0;i<j.networks.length;i++){
            var n=j.networks[i];
            h+='<div class="wifi-saved-item'+(n.connected?' connected':'')+'">';
            h+='<div class="wifi-saved-name">'+n.ssid+(n.connected?' &#x2713;':'')+'</div>';
            h+='<div class="wifi-saved-btns">';
            if(!n.connected) h+='<button class="wifi-btn-sm" onclick="connectWifi('+i+')">Connect</button>';
            h+='<button class="wifi-btn-sm del" onclick="deleteWifi('+i+')">Delete</button>';
            h+='</div></div>';
          }
          wifiSaved.innerHTML=h;
        }catch(e){}
      }
    };
    x.open('GET','/wifi_saved',true);x.send();
  }

})();
</script>
</body></html>
)rawliteral";

// ==================== MJPEG Stream Handler ====================

#define PART_BOUNDARY "frame"
static const char* STREAM_CONTENT_TYPE = "multipart/x-mixed-replace;boundary=" PART_BOUNDARY;
static const char* STREAM_BOUNDARY = "\r\n--" PART_BOUNDARY "\r\n";
static const char* STREAM_PART = "Content-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n";

static esp_err_t stream_handler(httpd_req_t *req) {
  camera_fb_t *fb = NULL;
  esp_err_t res = ESP_OK;
  char part_buf[64];

  res = httpd_resp_set_type(req, STREAM_CONTENT_TYPE);
  if (res != ESP_OK) return res;
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");

  Serial.println("Stream client connected");

  while (true) {
    fb = esp_camera_fb_get();
    if (!fb) {
      Serial.println("Camera capture failed");
      res = ESP_FAIL;
      break;
    }

    size_t hlen = snprintf(part_buf, sizeof(part_buf), STREAM_PART, fb->len);
    res = httpd_resp_send_chunk(req, STREAM_BOUNDARY, strlen(STREAM_BOUNDARY));
    if (res == ESP_OK) res = httpd_resp_send_chunk(req, part_buf, hlen);
    if (res == ESP_OK) res = httpd_resp_send_chunk(req, (const char *)fb->buf, fb->len);

    esp_camera_fb_return(fb);
    if (res != ESP_OK) break;
    delay(30);  // ~30fps cap, gives other tasks time to run
  }

  Serial.println("Stream client disconnected");
  return res;
}

// ==================== HTTP Handlers ====================

// ==================== Captive Portal ====================
// Simple welcome page that opens the real UI in the full browser
static const char captive_html[] PROGMEM = R"rawliteral(
<!DOCTYPE html><html><head>
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>PAWME Robot</title>
<style>
*{margin:0;padding:0;box-sizing:border-box}
body{font-family:-apple-system,BlinkMacSystemFont,sans-serif;background:#f0f0f5;
display:flex;align-items:center;justify-content:center;min-height:100vh;padding:20px}
.card{background:white;border-radius:20px;padding:40px 30px;text-align:center;
box-shadow:0 4px 20px rgba(0,0,0,0.08);max-width:340px;width:100%}
h1{font-size:28px;margin-bottom:6px}
p{color:#666;font-size:14px;margin-bottom:20px;line-height:1.5}
.addr{font-size:22px;font-weight:700;color:#e94560;letter-spacing:0.5px;
padding:14px;border-radius:12px;background:rgba(233,69,96,0.06);margin-bottom:16px}
.step{font-size:13px;color:#888;line-height:1.6}
.step b{color:#444}
.logo{width:64px;height:64px;border-radius:16px;box-shadow:0 3px 12px rgba(0,0,0,0.1);margin-bottom:12px}
</style></head><body>
<div class="card">
<img class="logo" src="/apple-touch-icon.png" alt="PAWME">
<h1>PAWME</h1>
<p>Connected! Open your browser and go to:</p>
<div class="addr">pawme.local</div>
<div style="font-size:11px;color:#aaa;margin-bottom:16px">or 192.168.4.1</div>
<div class="step"><b>Step 1:</b> Stay connected to PAWME-Robot WiFi<br>
<b>Step 2:</b> Open Chrome or Safari<br>
<b>Step 3:</b> Type <b>pawme.local</b> in the address bar</div>
</div></body></html>
)rawliteral";

// iOS captive portal check — return exact "Success" response so iOS
// considers the network as having internet and stops showing the dialog
static esp_err_t ios_captive_handler(httpd_req_t *req) {
  httpd_resp_set_type(req, "text/html");
  const char* success = "<HTML><HEAD><TITLE>Success</TITLE></HEAD><BODY>Success</BODY></HTML>";
  return httpd_resp_send(req, success, strlen(success));
}

// Captive portal handler for other platforms — shows info page
static esp_err_t captive_handler(httpd_req_t *req) {
  httpd_resp_set_type(req, "text/html");
  return httpd_resp_send(req, captive_html, strlen(captive_html));
}

static esp_err_t index_handler(httpd_req_t *req) {
  httpd_resp_set_type(req, "text/html");
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  return httpd_resp_send(req, index_html, strlen(index_html));
}

static esp_err_t control_handler(httpd_req_t *req) {
  char buf[100];
  int buf_len = httpd_req_get_url_query_len(req) + 1;

  if (buf_len > 1 && buf_len <= (int)sizeof(buf)) {
    httpd_req_get_url_query_str(req, buf, buf_len);
    char param[16];

    int drive = 0, turn = 0;
    bool hasMotor = false;

    if (httpd_query_key_value(buf, "d", param, sizeof(param)) == ESP_OK) {
      drive = constrain(atoi(param), -255, 255);
      hasMotor = true;
    }
    if (httpd_query_key_value(buf, "t", param, sizeof(param)) == ESP_OK) {
      turn = constrain(atoi(param), -255, 255);
      hasMotor = true;
    }

    if (hasMotor) {
      motorTargetDrive = drive;  // ramp task picks this up at 50 Hz
      motorTargetTurn  = turn;
      lastCmdTime = millis();
      joyTurnVal = turn;  // Store for eye tracking
    }

    if (httpd_query_key_value(buf, "s", param, sizeof(param)) == ESP_OK) {
      int tiltPct = constrain(atoi(param), 0, 100);
      if (tiltPct != 50) Serial.printf("Tilt cmd: s=%d\n", tiltPct);
      servoSetPercent(tiltPct);
      joyTiltPct = tiltPct;  // Store for eye tracking
    }

    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_sendstr(req, "OK");
    return ESP_OK;
  }

  httpd_resp_set_status(req, "400 Bad Request");
  httpd_resp_sendstr(req, "Bad");
  return ESP_OK;
}

// Restart stream server — called before reconnecting to clear stale sockets
void startStreamServer();  // forward declaration
static esp_err_t stream_restart_handler(httpd_req_t *req) {
  Serial.println("[Stream] Restarting stream server...");
  startStreamServer();
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  httpd_resp_sendstr(req, "OK");
  return ESP_OK;
}

static esp_err_t favicon_handler(httpd_req_t *req) {
  httpd_resp_set_status(req, "204 No Content");
  httpd_resp_send(req, NULL, 0);
  return ESP_OK;
}

static esp_err_t icon_handler(httpd_req_t *req) {
  httpd_resp_set_type(req, "image/jpeg");
  httpd_resp_set_hdr(req, "Cache-Control", "max-age=604800");  // cache for 7 days
  return httpd_resp_send(req, (const char*)pawme_icon_data, pawme_icon_len);
}

static esp_err_t laser_handler(httpd_req_t *req) {
  char buf[32];
  int buf_len = httpd_req_get_url_query_len(req) + 1;
  if (buf_len > 1 && buf_len <= (int)sizeof(buf)) {
    httpd_req_get_url_query_str(req, buf, buf_len);
    char param[8];
    if (httpd_query_key_value(buf, "s", param, sizeof(param)) == ESP_OK) {
      laserOn = (atoi(param) != 0);
      digitalWrite(LASER_PIN, laserOn ? LOW : HIGH);  // Active-low drive
      Serial.printf("Laser: %s\n", laserOn ? "ON" : "OFF");
    }
  }
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  httpd_resp_sendstr(req, laserOn ? "ON" : "OFF");
  return ESP_OK;
}

static esp_err_t snap_handler(httpd_req_t *req) {
  camera_fb_t *fb = esp_camera_fb_get();
  if (!fb) {
    httpd_resp_set_status(req, "503 Service Unavailable");
    return httpd_resp_sendstr(req, "Camera busy");
  }
  httpd_resp_set_type(req, "image/jpeg");
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  esp_err_t res = httpd_resp_send(req, (const char *)fb->buf, fb->len);
  esp_camera_fb_return(fb);
  Serial.println("Snap captured");
  return res;
}

static esp_err_t horn_handler(httpd_req_t *req) {
  playHorn();
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  httpd_resp_sendstr(req, "OK");
  return ESP_OK;
}

static esp_err_t heart_handler(httpd_req_t *req) {
  heartRequested = true;
  Serial.println("[Heart] Button pressed!");
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  httpd_resp_sendstr(req, "OK");
  return ESP_OK;
}

static esp_err_t sound_handler(httpd_req_t *req) {
  char buf[32];
  int buf_len = httpd_req_get_url_query_len(req) + 1;
  if (buf_len > 1 && buf_len <= (int)sizeof(buf)) {
    httpd_req_get_url_query_str(req, buf, buf_len);
    char param[8];
    if (httpd_query_key_value(buf, "enable", param, sizeof(param)) == ESP_OK) {
      soundEnabled = (atoi(param) != 0);
      Serial.printf("[Sound] Motor sound: %s\n", soundEnabled ? "ON" : "OFF");
    }
  }
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  httpd_resp_sendstr(req, soundEnabled ? "ON" : "OFF");
  return ESP_OK;
}

static esp_err_t temp_handler(httpd_req_t *req) {
  char json[160];
  char aBuf[8] = "N/A", oBuf[8] = "N/A", dBuf[8] = "N/A", rBuf[8] = "N/A";
  if (tempSensorOk) { snprintf(aBuf, sizeof(aBuf), "%.1f", lastAmbientC); snprintf(oBuf, sizeof(oBuf), "%.1f", lastObjectC); }
  if (distSensorOk && lastDistMM > 0) { snprintf(dBuf, sizeof(dBuf), "%d", lastDistMM); }
  else if (distSensorOk && lastDistMM <= 0) { snprintf(dBuf, sizeof(dBuf), "ERR"); }
  // RSSI: in AP mode, get first connected station's RSSI
  wifi_sta_list_t staList;
  if (esp_wifi_ap_get_sta_list(&staList) == ESP_OK && staList.num > 0) {
    snprintf(rBuf, sizeof(rBuf), "%d", staList.sta[0].rssi);
  }
  snprintf(json, sizeof(json), "{\"a\":\"%s\",\"o\":\"%s\",\"d\":\"%s\",\"b\":\"--\",\"r\":\"%s\"}", aBuf, oBuf, dBuf, rBuf);
  httpd_resp_set_type(req, "application/json");
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  return httpd_resp_sendstr(req, json);
}

// ==================== Settings HTTP Handlers ====================

static esp_err_t settings_get_handler(httpd_req_t *req) {
  String json = "{\"voice\":\"" + ttsVoice + "\",\"threshold\":" + String(snapThreshold) + "}";
  httpd_resp_set_type(req, "application/json");
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  return httpd_resp_sendstr(req, json.c_str());
}

static esp_err_t settings_set_handler(httpd_req_t *req) {
  char buf[64];
  int buf_len = httpd_req_get_url_query_len(req) + 1;
  if (buf_len > 1 && buf_len <= (int)sizeof(buf)) {
    httpd_req_get_url_query_str(req, buf, buf_len);
    char param[16];
    if (httpd_query_key_value(buf, "voice", param, sizeof(param)) == ESP_OK) {
      ttsVoice = String(param);
      Serial.printf("[Settings] Voice changed to: %s\n", ttsVoice.c_str());
      Preferences p;
      p.begin("settings", false);
      p.putString("voice", ttsVoice);
      p.end();
    }
    char thrParam[8];
    if (httpd_query_key_value(buf, "threshold", thrParam, sizeof(thrParam)) == ESP_OK) {
      int val = atoi(thrParam);
      if (val >= 5000 && val <= 30000) {
        snapThreshold = val;
        Serial.printf("[Settings] Snap threshold changed to: %d\n", snapThreshold);
        Preferences p;
        p.begin("settings", false);
        p.putInt("snap_thr", snapThreshold);
        p.end();
      }
    }
  }
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  httpd_resp_sendstr(req, "OK");
  return ESP_OK;
}

// ==================== WiFi Config HTTP Handlers ====================

static const char* getEncTypeStr(wifi_auth_mode_t authMode) {
  switch (authMode) {
    case WIFI_AUTH_OPEN:            return "Open";
    case WIFI_AUTH_WEP:             return "WEP";
    case WIFI_AUTH_WPA_PSK:         return "WPA";
    case WIFI_AUTH_WPA2_PSK:        return "WPA2";
    case WIFI_AUTH_WPA_WPA2_PSK:    return "WPA/WPA2";
    case WIFI_AUTH_WPA2_ENTERPRISE: return "Enterprise";
    default:                        return "Unknown";
  }
}

// GET /wifi_scan — triggers scan, returns JSON array
static esp_err_t wifi_scan_handler(httpd_req_t *req) {
  Serial.println("[WiFi] Scanning...");
  int n = WiFi.scanNetworks();  // simple blocking scan (matches old firmware)
  Serial.printf("[WiFi] Scan found %d networks\n", n);
  // Heap-allocate JSON buffer (stack too small for scan + buffer)
  char* json = (char*)malloc(2048);
  if (!json) {
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    return httpd_resp_sendstr(req, "[]");
  }
  char* p = json;
  p += sprintf(p, "[");
  for (int i = 0; i < n && (p - json) < 1900; i++) {
    if (i > 0) *p++ = ',';
    p += sprintf(p,
      "{\"ssid\":\"%s\",\"rssi\":%ld,\"enc\":\"%s\"}",
      WiFi.SSID(i).c_str(), WiFi.RSSI(i), getEncTypeStr(WiFi.encryptionType(i)));
  }
  *p++ = ']'; *p = '\0';
  WiFi.scanDelete();
  httpd_resp_set_type(req, "application/json");
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  esp_err_t ret = httpd_resp_sendstr(req, json);
  free(json);
  return ret;
}

// GET /wifi_saved — returns saved networks (no passwords exposed)
static esp_err_t wifi_saved_handler(httpd_req_t *req) {
  char json[512];
  char* p = json;
  p += snprintf(p, sizeof(json), "{\"networks\":[");
  for (int i = 0; i < savedNetworkCount; i++) {
    if (i > 0) *p++ = ',';
    p += snprintf(p, sizeof(json) - (p - json),
      "{\"ssid\":\"%s\",\"connected\":%s}",
      savedNetworks[i].ssid,
      (wifiSTAConnected && connectedNetworkIdx == i) ? "true" : "false");
  }
  p += snprintf(p, sizeof(json) - (p - json), "],\"sta\":%s,\"ip\":\"%s\"}",
    wifiSTAConnected ? "true" : "false",
    wifiSTAConnected ? WiFi.localIP().toString().c_str() : "");
  httpd_resp_set_type(req, "application/json");
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  return httpd_resp_sendstr(req, json);
}

// GET /wifi_save?ssid=XXX&pass=YYY — save a network
static esp_err_t wifi_save_handler(httpd_req_t *req) {
  char buf[256];
  int buf_len = httpd_req_get_url_query_len(req) + 1;
  if (buf_len > 1 && buf_len <= (int)sizeof(buf)) {
    httpd_req_get_url_query_str(req, buf, buf_len);
    char ssid[33] = {0}, pass[65] = {0};
    httpd_query_key_value(buf, "ssid", ssid, sizeof(ssid));
    httpd_query_key_value(buf, "pass", pass, sizeof(pass));
    // Decode %XX and + from URL encoding
    urlDecode(ssid);
    urlDecode(pass);
    if (strlen(ssid) > 0) {
      bool ok = addSavedNetwork(ssid, pass);
      httpd_resp_set_type(req, "application/json");
      httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
      return httpd_resp_sendstr(req, ok ? "{\"ok\":true}" : "{\"ok\":false,\"err\":\"max networks\"}");
    }
  }
  httpd_resp_set_type(req, "application/json");
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  return httpd_resp_sendstr(req, "{\"ok\":false,\"err\":\"missing params\"}");
}

// GET /wifi_delete?idx=N — delete saved network
static esp_err_t wifi_delete_handler(httpd_req_t *req) {
  char buf[32];
  int buf_len = httpd_req_get_url_query_len(req) + 1;
  bool ok = false;
  if (buf_len > 1 && buf_len <= (int)sizeof(buf)) {
    httpd_req_get_url_query_str(req, buf, buf_len);
    char param[4];
    if (httpd_query_key_value(buf, "idx", param, sizeof(param)) == ESP_OK) {
      ok = deleteSavedNetwork(atoi(param));
    }
  }
  httpd_resp_set_type(req, "application/json");
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  return httpd_resp_sendstr(req, ok ? "{\"ok\":true}" : "{\"ok\":false}");
}

// GET /wifi_connect?idx=N — connect to a saved network
static esp_err_t wifi_connect_handler(httpd_req_t *req) {
  char buf[32];
  int buf_len = httpd_req_get_url_query_len(req) + 1;
  bool ok = false;
  if (buf_len > 1 && buf_len <= (int)sizeof(buf)) {
    httpd_req_get_url_query_str(req, buf, buf_len);
    char param[4];
    if (httpd_query_key_value(buf, "idx", param, sizeof(param)) == ESP_OK) {
      ok = connectToSavedNetwork(atoi(param));
    }
  }
  httpd_resp_set_type(req, "application/json");
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  return httpd_resp_sendstr(req, ok ? "{\"ok\":true}" : "{\"ok\":false}");
}

// ==================== AI Mode HTTP Handlers ====================

static esp_err_t ai_record_handler(httpd_req_t *req) {
  char buf[32];
  int buf_len = httpd_req_get_url_query_len(req) + 1;
  if (buf_len > 1 && buf_len <= (int)sizeof(buf)) {
    httpd_req_get_url_query_str(req, buf, buf_len);
    char param[8];
    if (httpd_query_key_value(buf, "state", param, sizeof(param)) == ESP_OK) {
      if (strcmp(param, "start") == 0) {
        aiStartRecording();
      } else if (strcmp(param, "stop") == 0) {
        aiStopRecording();
      }
    }
  }
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  httpd_resp_sendstr(req, "OK");
  return ESP_OK;
}

static esp_err_t ai_status_handler(httpd_req_t *req) {
  const char* stateStr = "idle";
  switch (aiState) {
    case AI_IDLE:       stateStr = "idle"; break;
    case AI_RECORDING:  stateStr = "recording"; break;
    case AI_PROCESSING: stateStr = "processing"; break;
    case AI_SPEAKING:   stateStr = "speaking"; break;
  }

  // Build JSON response with state and last texts
  // Escape quotes in response text
  String safeResponse = lastAIResponse;
  safeResponse.replace("\"", "\\\"");
  String safeUser = lastUserText;
  safeUser.replace("\"", "\\\"");

  String json = "{\"state\":\"" + String(stateStr) +
    "\",\"wifi\":" + String(wifiSTAConnected ? "true" : "false") +
    ",\"reply\":\"" + safeResponse +
    "\",\"user\":\"" + safeUser + "\"}";

  httpd_resp_set_type(req, "application/json");
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  return httpd_resp_sendstr(req, json.c_str());
}

// ==================== Mode Switch Handler ====================

static esp_err_t mode_handler(httpd_req_t *req) {
  char buf[32];
  int buf_len = httpd_req_get_url_query_len(req) + 1;
  if (buf_len > 1 && buf_len <= (int)sizeof(buf)) {
    httpd_req_get_url_query_str(req, buf, buf_len);
    char param[8];
    if (httpd_query_key_value(buf, "m", param, sizeof(param)) == ESP_OK) {
      if (strcmp(param, "rc") == 0) {
        // Enter RC mode
        Serial.println("[Mode] -> RC");
        rcModeActive = true;
        lastRCHeartbeat = millis();  // start heartbeat watchdog

        // Give snap task time to release mic
        vTaskDelay(pdMS_TO_TICKS(300));

        // Re-init speaker for FM synth motor sounds
        speaker.setPins(I2S_BCLK, I2S_LRC, I2S_DOUT);
        if (speaker.begin(I2S_MODE_STD, HORN_SAMPLE_RATE, I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO)) {
          speakerOk = true;
        }
        aiModeActive = false;  // allow FM synth

        // Switch to joystick expression tracking
        exprMode = EXPR_JOYSTICK;
        lastJoystickActivity = millis();
        currentEyeDir = (EyeDirection)255;

      } else if (strcmp(param, "ai") == 0) {
        // Enter AI mode
        Serial.println("[Mode] -> AI");
        rcModeActive = false;

        // Suppress FM synth, release speaker for mic
        aiModeActive = true;
        speaker.end();
        delay(50);
        speakerOk = false;

        // Stop motors (safety)
        motorsStop();

        // Switch to AI expression mode
        exprMode = EXPR_AI;
        lastDrawnAIState = (AIState)255;
        drawRGBFrame(expr_joy_bliss);
      }
    }
  }
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  httpd_resp_sendstr(req, "OK");
  return ESP_OK;
}

// ==================== RC Heartbeat Ping ====================

static esp_err_t rc_ping_handler(httpd_req_t *req) {
  lastRCHeartbeat = millis();
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  httpd_resp_sendstr(req, "OK");
  return ESP_OK;
}

// ==================== Start Servers ====================

void startServers() {
  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  config.server_port = 80;
  config.ctrl_port = 32768;
  config.max_uri_handlers = 24;  // AI + settings + WiFi + mode + ping endpoints
  config.stack_size = 8192;      // larger stack for WiFi scan handler

  httpd_uri_t index_uri = { .uri = "/",            .method = HTTP_GET, .handler = index_handler,   .user_ctx = NULL };
  httpd_uri_t ctrl_uri  = { .uri = "/control",     .method = HTTP_GET, .handler = control_handler, .user_ctx = NULL };
  httpd_uri_t temp_uri  = { .uri = "/temp",        .method = HTTP_GET, .handler = temp_handler,    .user_ctx = NULL };
  httpd_uri_t laser_uri = { .uri = "/laser",       .method = HTTP_GET, .handler = laser_handler,   .user_ctx = NULL };
  httpd_uri_t horn_uri  = { .uri = "/horn",        .method = HTTP_GET, .handler = horn_handler,    .user_ctx = NULL };
  httpd_uri_t heart_uri = { .uri = "/heart",       .method = HTTP_GET, .handler = heart_handler,   .user_ctx = NULL };
  httpd_uri_t sound_uri = { .uri = "/sound",       .method = HTTP_GET, .handler = sound_handler,   .user_ctx = NULL };
  httpd_uri_t snap_uri  = { .uri = "/snap",        .method = HTTP_GET, .handler = snap_handler,    .user_ctx = NULL };
  httpd_uri_t fav_uri   = { .uri = "/favicon.ico", .method = HTTP_GET, .handler = favicon_handler, .user_ctx = NULL };
  httpd_uri_t ai_rec_uri = { .uri = "/ai_record",  .method = HTTP_GET, .handler = ai_record_handler, .user_ctx = NULL };
  httpd_uri_t ai_st_uri  = { .uri = "/ai_status",  .method = HTTP_GET, .handler = ai_status_handler, .user_ctx = NULL };
  httpd_uri_t set_get_uri = { .uri = "/settings_get", .method = HTTP_GET, .handler = settings_get_handler, .user_ctx = NULL };
  httpd_uri_t set_set_uri = { .uri = "/settings_set", .method = HTTP_GET, .handler = settings_set_handler, .user_ctx = NULL };
  httpd_uri_t wf_scan_uri  = { .uri = "/wifi_scan",    .method = HTTP_GET, .handler = wifi_scan_handler,    .user_ctx = NULL };
  httpd_uri_t wf_saved_uri = { .uri = "/wifi_saved",   .method = HTTP_GET, .handler = wifi_saved_handler,   .user_ctx = NULL };
  httpd_uri_t wf_save_uri  = { .uri = "/wifi_save",    .method = HTTP_GET, .handler = wifi_save_handler,    .user_ctx = NULL };
  httpd_uri_t wf_del_uri   = { .uri = "/wifi_delete",  .method = HTTP_GET, .handler = wifi_delete_handler,  .user_ctx = NULL };
  httpd_uri_t wf_conn_uri  = { .uri = "/wifi_connect", .method = HTTP_GET, .handler = wifi_connect_handler, .user_ctx = NULL };
  httpd_uri_t mode_uri     = { .uri = "/mode",         .method = HTTP_GET, .handler = mode_handler,         .user_ctx = NULL };
  httpd_uri_t ping_uri     = { .uri = "/rc_ping",     .method = HTTP_GET, .handler = rc_ping_handler,      .user_ctx = NULL };

  if (httpd_start(&control_httpd, &config) == ESP_OK) {
    httpd_register_uri_handler(control_httpd, &index_uri);
    httpd_register_uri_handler(control_httpd, &ctrl_uri);
    httpd_register_uri_handler(control_httpd, &temp_uri);
    httpd_register_uri_handler(control_httpd, &laser_uri);
    httpd_register_uri_handler(control_httpd, &horn_uri);
    httpd_register_uri_handler(control_httpd, &heart_uri);
    httpd_register_uri_handler(control_httpd, &sound_uri);
    httpd_register_uri_handler(control_httpd, &snap_uri);
    httpd_register_uri_handler(control_httpd, &fav_uri);
    httpd_uri_t icon_uri = { .uri = "/apple-touch-icon.png", .method = HTTP_GET, .handler = icon_handler, .user_ctx = NULL };
    httpd_register_uri_handler(control_httpd, &icon_uri);
    httpd_uri_t sr_uri = { .uri = "/stream_restart", .method = HTTP_GET, .handler = stream_restart_handler, .user_ctx = NULL };
    httpd_register_uri_handler(control_httpd, &sr_uri);
    httpd_register_uri_handler(control_httpd, &ai_rec_uri);
    httpd_register_uri_handler(control_httpd, &ai_st_uri);
    httpd_register_uri_handler(control_httpd, &set_get_uri);
    httpd_register_uri_handler(control_httpd, &set_set_uri);
    httpd_register_uri_handler(control_httpd, &wf_scan_uri);
    httpd_register_uri_handler(control_httpd, &wf_saved_uri);
    httpd_register_uri_handler(control_httpd, &wf_save_uri);
    httpd_register_uri_handler(control_httpd, &wf_del_uri);
    httpd_register_uri_handler(control_httpd, &wf_conn_uri);
    httpd_register_uri_handler(control_httpd, &mode_uri);
    httpd_register_uri_handler(control_httpd, &ping_uri);

    // Captive portal routes — intercept connectivity check URLs
    httpd_uri_t cp1 = { .uri = "/hotspot-detect.html",  .method = HTTP_GET, .handler = ios_captive_handler, .user_ctx = NULL };
    httpd_uri_t cp2 = { .uri = "/generate_204",         .method = HTTP_GET, .handler = captive_handler, .user_ctx = NULL };
    httpd_uri_t cp3 = { .uri = "/connecttest.txt",      .method = HTTP_GET, .handler = captive_handler, .user_ctx = NULL };
    httpd_uri_t cp4 = { .uri = "/ncsi.txt",             .method = HTTP_GET, .handler = captive_handler, .user_ctx = NULL };
    httpd_uri_t cp5 = { .uri = "/redirect",             .method = HTTP_GET, .handler = captive_handler, .user_ctx = NULL };
    httpd_uri_t cp6 = { .uri = "/canonical.html",       .method = HTTP_GET, .handler = captive_handler, .user_ctx = NULL };
    httpd_register_uri_handler(control_httpd, &cp1);
    httpd_register_uri_handler(control_httpd, &cp2);
    httpd_register_uri_handler(control_httpd, &cp3);
    httpd_register_uri_handler(control_httpd, &cp4);
    httpd_register_uri_handler(control_httpd, &cp5);
    httpd_register_uri_handler(control_httpd, &cp6);

    Serial.println("[OK] Control server on port 80 (with captive portal)");
  }

  startStreamServer();
}

void startStreamServer() {
  if (stream_httpd) {
    httpd_stop(stream_httpd);
    stream_httpd = NULL;
    delay(100);
  }
  httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
  cfg.server_port = 81;
  cfg.ctrl_port = 32769;
  httpd_uri_t stream_uri = { .uri = "/stream", .method = HTTP_GET, .handler = stream_handler, .user_ctx = NULL };
  if (httpd_start(&stream_httpd, &cfg) == ESP_OK) {
    httpd_register_uri_handler(stream_httpd, &stream_uri);
    Serial.println("[OK] Stream server on port 81");
  } else {
    Serial.println("[ERR] Stream server failed to start");
  }
}

// ==================== Setup ====================

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println("\n\n================================");
  Serial.println("  PAWME Main Code v1");
  Serial.println("================================\n");

  motorsInit();
  Serial.println("[OK] Motors initialized");

  laserInit();
  speakerInit();
  // Sound engine started AFTER WiFi to avoid Core 0 watchdog timeout

  // I2C sensors
  tempSensorInit();
  distSensorInit();

  // LED face display (must init AFTER Wire.begin in tempSensorInit,
  // and AFTER distSensorInit to avoid I2C address conflicts)
  displayInit();

  cameraInit();

  // Servo init AFTER camera so camera claims its LEDC channel first
  servoInit();

  // WiFi: AP + STA dual mode (AP for robot control, STA for internet/AI)
  WiFi.persistent(false);         // don't store creds in ESP32 internal flash
  WiFi.setAutoReconnect(false);   // we manage reconnection ourselves
  WiFi.mode(WIFI_MODE_APSTA);
  WiFi.softAP(AP_SSID, AP_PASS);
  delay(100);
  Serial.printf("[OK] WiFi AP: %s (pass: %s)\n", AP_SSID, AP_PASS);
  Serial.printf("[OK] AP IP: %s\n", WiFi.softAPIP().toString().c_str());

  // Start DNS server for captive portal — redirects all domains to 192.168.4.1
  dnsServer.start(53, "*", WiFi.softAPIP());
  Serial.println("[OK] Captive portal DNS started");

  // Start mDNS so users can access http://pawme.local
  if (MDNS.begin("pawme")) {
    MDNS.addService("http", "tcp", 80);
    Serial.println("[OK] mDNS: http://pawme.local");
  } else {
    Serial.println("[WARN] mDNS failed to start");
  }

  // Load saved WiFi networks from NVS and try connecting
  loadSavedNetworks();
  if (savedNetworkCount > 0) {
    connectToAnySavedNetwork();
  } else {
    Serial.println("[WiFi] No saved networks — use Settings to add one");
  }

  // Start FM synth sound engine AFTER WiFi (both share Core 0)
  startSoundEngine();

  // Load saved settings from NVS
  {
    Preferences p;
    p.begin("settings", true);
    ttsVoice = p.getString("voice", "alloy");
    snapThreshold = p.getInt("snap_thr", 15000);
    p.end();
    Serial.printf("[Settings] Voice: %s, Snap threshold: %d\n", ttsVoice.c_str(), snapThreshold);
  }

  startServers();

  // Play boot animation on LED face after everything is initialized
  playBootAnimation();
  lastJoystickActivity = millis();

  // --- AI-Default Mode: start in AI mode with snap detection ---
  exprMode = EXPR_AI;
  lastDrawnAIState = (AIState)255;  // force first draw
  aiModeActive = true;              // suppress FM synth (snap mic needs I2S)
  drawRGBFrame(expr_joy_bliss);     // default idle face

  // Release speaker so snap detection mic can use I2S
  speaker.end();
  delay(50);
  speakerOk = false;

  // Start snap detection background task on core 0
  xTaskCreatePinnedToCore(snapDetectionTask, "snap_det", 4096, NULL, 3, &snapTaskHandle, 0);

  Serial.println("\n--- Ready! ---");
  Serial.println("AI mode active -- double-snap to talk");
  Serial.println("Open http://192.168.4.1 for remote control");
}

// ==================== Loop ====================

void loop() {
  dnsServer.processNextRequest();  // captive portal DNS

  if (motorsRunning && (millis() - lastCmdTime > MOTOR_TIMEOUT_MS)) {
    motorsStop();
    Serial.println("[Safety] Motors stopped - timeout");
  }

  // RC heartbeat watchdog: auto-switch to AI mode if RC page stops pinging
  if (rcModeActive && lastRCHeartbeat > 0 && (millis() - lastRCHeartbeat > RC_HEARTBEAT_TIMEOUT)) {
    Serial.println("[Watchdog] RC heartbeat timeout — switching to AI mode");
    lastRCHeartbeat = 0;  // prevent re-triggering
    rcModeActive = false;
    aiModeActive = true;
    speaker.end();
    delay(50);
    speakerOk = false;
    motorsStop();
    exprMode = EXPR_AI;
    lastDrawnAIState = (AIState)255;
    drawRGBFrame(expr_joy_bliss);
  }

  // Update expression state machine (joystick tracking, idle, heart)
  updateExpressionState();

  // Read sensors every ~1s
  static unsigned long lastSensorRead = 0;
  if (millis() - lastSensorRead > 1000) {
    lastSensorRead = millis();
    tempSensorRead();
    distSensorRead();
  }

  delay(50);
}
