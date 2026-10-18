#include "esp_camera.h"
#include "ESP_I2S.h"
#include "wav_header.h"
#include "sample.h"
#include "FS.h"
#include "SD_MMC.h"
#include "SPI.h"
#include <WiFi.h>
#include <Wire.h>
#include "driver/ledc.h"
// #include <Servo.h>
#include <ESP32Servo.h>

#include "IS31FL3733.h"

using namespace IS31FL3733;

// Function prototypes for the read and write functions defined later in the file.
uint8_t i2c_read_reg(const uint8_t i2c_addr, const uint8_t reg_addr, uint8_t *buffer, const uint8_t length);
uint8_t i2c_write_reg(const uint8_t i2c_addr, const uint8_t reg_addr, const uint8_t *buffer, const uint8_t count);


IS31FL3733Driver driver(ADDR::VCC, ADDR::VCC, &i2c_read_reg, &i2c_write_reg);

/**
 * @brief Current state of the finite state machine.
 * 
 */
// volatile auto ledState = LedState::ABMNotStarted;

/**
 * @brief Read a buffer of data from the specified register.
 * 
 * @param i2c_addr I2C address of the device to read the data from.
 * @param reg_addr Address of the register to read from.
 * @param buffer Buffer to read the data into.
 * @param length Length of the buffer.
 * @return uint8_t 
 */
uint8_t i2c_read_reg(const uint8_t i2c_addr, const uint8_t reg_addr, uint8_t *buffer, const uint8_t length)
{
  Wire.beginTransmission(i2c_addr);
  Wire.write(reg_addr);
  Wire.endTransmission();
  byte bytesRead = Wire.requestFrom(i2c_addr, length);
  for (int i = 0; i < bytesRead && i < length; i++)
  {
    buffer[i] = Wire.read();
  }
  return bytesRead;
}

/**
 * @brief Writes a buffer to the specified register. It is up to the caller to ensure the count of
 * bytes to write doesn't exceed 31, which is the Arduino's write buffer size (32) minus one byte for
 * the register address.
 * 
 * @param i2c_addr I2C address of the device to write the data to.
 * @param reg_addr Address of the register to write to.
 * @param buffer Pointer to an array of bytes to write.
 * @param count Number of bytes in the buffer.
 * @return uint8_t 0 if success, non-zero on error.
 */
uint8_t i2c_write_reg(const uint8_t i2c_addr, const uint8_t reg_addr, const uint8_t *buffer, const uint8_t count)
{
  Wire.beginTransmission(i2c_addr);
  Wire.write(reg_addr);
  Wire.write(buffer, count);
  return Wire.endTransmission();
}


Servo myservo;  // create servo object to control a servo
// 16 servo objects can be created on the ESP32

int pos = 0;    // variable to store the servo position
// Recommended PWM GPIO pins on the ESP32 include 2,4,12-19,21-23,25-27,32-33 
int servoPin = 43;

#define IS31FL3733_ADDR1 0x50 
#define IS31FL3733_ADDR2 0x5F
#define SDB_PIN 9 // GPIO connected to SDB pin (Shutdown/Reset) -> This pin is hardware controlled on Rolling Robot. 
#define POWER_ON_PIN 15 //Only for Zippy Device

// Register Addresses
#define PAGE_SELECT_COMMAND 0xFD
#define REG_CONFIG 0x00
#define REG_GCC 0x01
#define REG_UPDATE 0x0C

// Page selection
#define PAGE_LED 0x00
#define PAGE_CONFIG 0x03

/* Bits to control the PSWL register options */
#define PSWL_DISABLE   (0x00)  /* Disable write to page select register */
#define PSWL_ENABLE    (0xC5)  /* Enable write to page select register */

/* Addresses for the common registers */
// #define PSR             (0xFD) /* Common: page select register. Write only */
#define PSWL            (0xFE) /* Common: page select register write lock. Read/write */
#define IMR             (0xF0) /* Common: interrupt mask register. Write only */
#define ISR             (0xF1) /* Common: interrupt status register. Read only */


void writeReg(uint8_t page, uint8_t reg, uint8_t data) {
    Wire.beginTransmission(IS31FL3733_ADDR1);
    Wire.write(PAGE_SELECT_COMMAND);
    Wire.write(page);
    Wire.endTransmission();
    
    Wire.beginTransmission(IS31FL3733_ADDR1);
    Wire.write(reg);
    Wire.write(data);
    Wire.endTransmission();
}

void enable_write_access_to_page_select_reg()
{
      Wire.beginTransmission(IS31FL3733_ADDR1);
    Wire.write(PSWL);
    Wire.write(PSWL_ENABLE);
    Wire.endTransmission();
}
// /**
//  * @brief Interrupt handler for when ABM finishes.
//  * 
//  */
// void abm_completed()
// {
//   ledState = LedState::ABMComplete;
// }

// ESP32 Servo Test using LEDC PWM

#define SERVO_PIN 43
#define SERVO_PWM_CHANNEL 1
#define SERVO_PWM_FREQ 50          // 50Hz for servo
#define SERVO_PWM_RESOLUTION 16    // high resolution

// duty range for 0° and 180°
#define SERVO_MIN 1638   // ~0.5 ms pulse
#define SERVO_MAX 8192   // ~2.5 ms pulse

// Replace with your WiFi credentials
const char *ssid = "Test";
const char *password = "Test123@";

//Camera Pins
#define CAM_BOARD "CAMERA_MODEL_XIAO_ESP32S3"
#define PWDN_GPIO_NUM -1
#define RESET_GPIO_NUM -1
#define XCLK_GPIO_NUM 10
#define SIOD_GPIO_NUM 40
#define SIOC_GPIO_NUM 39

#define Y9_GPIO_NUM 48
#define Y8_GPIO_NUM 11
#define Y7_GPIO_NUM 12
#define Y6_GPIO_NUM 14
#define Y5_GPIO_NUM 16
#define Y4_GPIO_NUM 18
#define Y3_GPIO_NUM 17
#define Y2_GPIO_NUM 15
#define VSYNC_GPIO_NUM 38
#define HREF_GPIO_NUM 47
#define PCLK_GPIO_NUM 13
// 
//MIC_SPEAKER_PINS
#define BUTTON_PIN 0
#define LED_PIN 3
#define SAMPLE_RATE (4000)  // The sample rate is tested with OpenAI and selected.
#define DATA_PIN (41)
#define CLOCK_PIN (42)
#define SPEAKER_BCLK (7)
#define SPEAKER_WS (8)
#define SPEAKER_DOUT (44)

//I2C Pins
#define I2C_SDA 5
#define I2C_SCL 6

I2SClass I2S;
// bool isRecording = false;
uint8_t *wavBuffer = NULL;
size_t wavBufferSize = 0;

// Storage settings
int sdMinCardFreeSpace = 100;     // Minimum amount of card free Megabytes before sdFreeSpaceMode action is enabled
int sdFreeSpaceMode = 1;          // 0 - No Check, 1 - Delete oldest dir, 2 - Upload oldest dir to FTP/HFS and then delete on SD
bool formatIfMountFailed = true;  // Auto format the file system if mount failed. Set to false to not auto format.
static bool use1bitMode = true;
static int sdmmcFreq = BOARD_MAX_SDMMC_FREQ;  // board specific default SD_MMC speed
// Define SD Pins
#define SD_MMC_CLK 7
#define SD_MMC_CMD 9
#define SD_MMC_D0 8

//For Laser
#define PWM_PIN 9         // GPIO 9 (IO9)
#define PWM_CHANNEL 0     // Choose channel (0–7 are fine)
#define PWM_FREQ 1000     // 1 kHz PWM frequency
#define PWM_RESOLUTION 8  // 8-bit resolution (0–255 duty cycle)
// The max duty cycle value based on PWM resolution (will be 255 if resolution is 8 bits)
const int MAX_DUTY_CYCLE = (int)(pow(2, PWM_RESOLUTION) - 1);

const int LED_OUTPUT_PIN = 18;

const int DELAY_MS = 4;  // delay between fade increments

//For Buzzer
#define BUZZER_PIN 41          //To be verified once.
#define BUZZ_PWM_CHANNEL 1     // Choose channel (0–7 are fine)
#define BUZZ_PWM_FREQ 1000     // 1 kHz PWM frequency
#define BUZZ_PWM_RESOLUTION 8  // 8-bit resolution (0–255 duty cycle)

//For Motors
// Pin mapping (ESP32-S3 → Motor Driver)
#define LEFT_MOTOR_IN1 1   // AIN1 → Left Motor +
#define LEFT_MOTOR_IN2 2   // AIN2 → Left Motor -
#define RIGHT_MOTOR_IN1 4  // BIN1 → Right Motor -
#define RIGHT_MOTOR_IN2 3  // BIN2 → Right Motor +

// Delay between movements (ms)
#define MOVE_DELAY 5000


void setup() {
  // put your setup code here, to run once:
  Serial.begin(115200);
  Serial.println("Starting Test Firmware....");

  // wifi_test();
  camera_test();
  mic_test();
  sd_card_test();
  for(int i = 0; i < 4; i ++)
  {
  speaker_test();
  delay(1000);
  }
  i2c_devices_test();
  laser_test();
  // buzzer_test();
  servo_test();
  display_test();
}

void loop() {
  // put your main code here, to run repeatedly:
    // motors_test();

}

void display_test()
{

//  Wire.begin(I2C_SDA, I2C_SCL);

  // Enable the IS31FL3733 chip by setting the SDB pin high.
  // pinMode(SDB_PIN, OUTPUT);
  // digitalWrite(SDB_PIN, HIGH);

  // // Register for interrupts when ABM completes.
  // pinMode(INTB_PIN, INPUT_PULLUP);
  // attachInterrupt(digitalPinToInterrupt(INTB_PIN), abm_completed, CHANGE);

  // Wait for serial to connect so the debug output can be seen.
  // while (!Serial)
  //   ; // Waiting for Serial Monitor

  Serial.print("\nIS31FL3733B test of driver at address 0x");
  Serial.println(driver.GetI2CAddress(), HEX);
  Serial.println("Waiting 5 seconds to begin.");

  // This gives enough time to start up a connected logic analyzer
  // delay(5000);

  Serial.println("Initializing");
  driver.Init();

  Serial.println("Setting global current control to half");
  driver.SetGCC(127);

  Serial.println("Setting PWM state for all LEDs to half power");
  driver.SetLEDMatrixPWM(128);

  // Serial.println("Setting state of all LEDs to ON");
  // driver.SetState(heart);

  // Turn on all LEDs in the matrix
// driver.SetLEDMatrixState(LED_STATE::ON);
driver.SetLEDSingleState(0, 6, LED_STATE::ON);
driver.SetLEDSingleState(0, 7, LED_STATE::ON);
driver.SetLEDSingleState(0, 8, LED_STATE::ON);

}

#define BOTTOM_MOST 1800
#define CENTRE 1600
#define TOP_MOST 1400
void servo_test()
{
  Serial.println("Starting Servo Test");
	// Allow allocation of all timers
	// ESP32PWM::allocateTimer(0);
	// ESP32PWM::allocateTimer(1);
	ESP32PWM::allocateTimer(2);
	// ESP32PWM::allocateTimer(0);
	myservo.setPeriodHertz(50);    // standard 50 hz servo
	myservo.attach(servoPin, TOP_MOST, BOTTOM_MOST); // attaches the servo on pin 18 to the servo object

  myservo.writeMicroseconds(CENTRE); //Bring it to centre.
  delay(3000);
	// using default min/max of 1000us and 2000us
	// different servos may require different min/max settings
	// for an accurate 0 to 180 sweep

  	for (pos = CENTRE; pos <= BOTTOM_MOST; pos += 1) { // goes from 0 degrees to 180 degrees
		// in steps of 1 degree
		myservo.writeMicroseconds(pos);    // tell servo to go to position in variable 'pos'
		delay(15);             // waits 15ms for the servo to reach the position
	}

  delay(10000);
	for (pos = BOTTOM_MOST; pos >= TOP_MOST; pos -= 1) { // goes from 180 degrees to 0 degrees
		myservo.writeMicroseconds(pos);    // tell servo to go to position in variable 'pos'
		delay(15);             // waits 15ms for the servo to reach the position
	}

  delay(10000);
  myservo.writeMicroseconds(CENTRE); //Bring it to centre.

Serial.println("Servo Test Done");

}

void listDir(fs::FS &fs, const char *dirname, uint8_t levels) {
  Serial.printf("Listing directory: %s\n", dirname);

  File root = fs.open(dirname);
  if (!root) {
    Serial.println("SD Test Failed");
    return;
  }
  if (!root.isDirectory()) {
    Serial.println("Not a directory");
    return;
  }

  File file = root.openNextFile();
  while (file) {
    if (file.isDirectory()) {
      Serial.print("  DIR : ");
      Serial.println(file.name());
      if (levels) {
        listDir(fs, file.name(), levels - 1);
      }
    } else {
      Serial.print("  FILE: ");
      Serial.print(file.name());
      Serial.print("\tSIZE: ");
      Serial.println(file.size());
    }
    file = root.openNextFile();
  }
  Serial.println("SD Test Passed");
}

void sd_card_test() {
  // Initialize SD_MMC with custom pins
  // if (!SD_MMC.setPins(SD_MMC_CLK, SD_MMC_CMD, SD_MMC_D0)) {
  //   Serial.println("⚠️ Failed to set SD_MMC pins!");
  //   return;
  // }
  SD_MMC.setPins(SD_MMC_CLK, SD_MMC_CMD, SD_MMC_D0);

  if (!SD_MMC.begin("/sdcard", use1bitMode, formatIfMountFailed, sdmmcFreq)) {  // true = 1-bit mode (needed if only D0 connected)
    Serial.println("Card Mount Failed!");
    return;
  }

  uint8_t cardType = SD_MMC.cardType();

  if (cardType == CARD_NONE) {
    Serial.println("No SD card attached!");
    return;
  }

  Serial.print("SD Card Type: ");
  if (cardType == CARD_MMC) {
    Serial.println("MMC");
  } else if (cardType == CARD_SD) {
    Serial.println("SDSC");
  } else if (cardType == CARD_SDHC) {
    Serial.println("SDHC");
  } else {
    Serial.println("UNKNOWN");
  }

  uint64_t cardSize = SD_MMC.cardSize() / (1024 * 1024);
  Serial.printf("SD Card Size: %lluMB\n", cardSize);

  listDir(SD_MMC, "/", 0);
}

void i2c_devices_test() {
  // pinMode(I2C_SDA, INPUT_PULLUP);
  // pinMode(I2C_SCL, INPUT_PULLUP);
  Wire.begin(I2C_SDA, I2C_SCL);  // SDA, SCL defaults (GPIO21, GPIO22 on ESP32, but can be changed)

  byte error, address;
  int nDevices;

  Serial.println("Scanning...");

  nDevices = 0;
  for (address = 1; address < 127; address++) {
    Wire.beginTransmission(address);
    error = Wire.endTransmission();

    if (error == 0) {
      Serial.print("I2C device found at address 0x");
      if (address < 16) Serial.print("0");
      Serial.print(address, HEX);
      Serial.println(" !");

      nDevices++;
    } else if (error == 4) {
      Serial.print("Unknown error at address 0x");
      if (address < 16) Serial.print("0");
      Serial.println(address, HEX);
    }
  }
  if (nDevices != 2)
    Serial.println("No I2C devices found\n");
  else
    Serial.println("Scan complete, I2C Devices found\n");
}

void laser_test() {
  delay(2000);
  Serial.println("Starting Laser Test");
  // Configure PWM channel
  // ledcSetup(PWM_CHANNEL, PWM_FREQ, PWM_RESOLUTION);

  // // Attach channel to GPIO
  // ledcAttachPin(PWM_PIN, PWM_CHANNEL);

  // // Start with 50% duty cycle
  // ledcWrite(PWM_CHANNEL, 128);  // 128/255 = ~50%
  ledcAttachChannel(PWM_PIN, PWM_FREQ, PWM_RESOLUTION, PWM_CHANNEL);

  // fade up PWM on given channel
  for (int dutyCycle = 0; dutyCycle <= MAX_DUTY_CYCLE; dutyCycle++) {
    ledcWriteChannel(PWM_CHANNEL, dutyCycle);
    delay(10);
  }

  // fade down PWM on given channel
  for (int dutyCycle = MAX_DUTY_CYCLE; dutyCycle >= 0; dutyCycle--) {
    ledcWriteChannel(PWM_CHANNEL, dutyCycle);
    delay(10);
  }

  Serial.println("Laser Test Done");
  delay(2000);
}

void buzzer_test() {
  Serial.println("Starting Buzzer Test");
  ledcAttachChannel(BUZZER_PIN, BUZZ_PWM_FREQ, BUZZ_PWM_RESOLUTION, BUZZ_PWM_CHANNEL);
  ledcWriteChannel(BUZZ_PWM_CHANNEL, 200);
  // pinMode(BUZZER_PIN, OUTPUT);
  // digitalWrite(BUZZER_PIN, HIGH);  // Turn buzzer ON
  delay(3000);  // 3 second
  ledcWriteChannel(BUZZ_PWM_CHANNEL, 0);
  // digitalWrite(BUZZER_PIN, LOW);   // Turn buzzer OFF
  // delay(1000);
  Serial.println("Buzzer Test Done");
}

void motors_test() {
  Serial.println("Starting Motors Test");
  // Set motor control pins as outputs
  pinMode(LEFT_MOTOR_IN1, OUTPUT);
  pinMode(LEFT_MOTOR_IN2, OUTPUT);
  pinMode(RIGHT_MOTOR_IN1, OUTPUT);
  pinMode(RIGHT_MOTOR_IN2, OUTPUT);

  //Forward
  digitalWrite(LEFT_MOTOR_IN1, HIGH);
  digitalWrite(LEFT_MOTOR_IN2, LOW);

  digitalWrite(RIGHT_MOTOR_IN1, HIGH);
  digitalWrite(RIGHT_MOTOR_IN2, LOW);

  delay(MOVE_DELAY);

  // Backward
  digitalWrite(LEFT_MOTOR_IN1, LOW);
  digitalWrite(LEFT_MOTOR_IN2, HIGH);

  digitalWrite(RIGHT_MOTOR_IN1, LOW);
  digitalWrite(RIGHT_MOTOR_IN2, HIGH);

  delay(MOVE_DELAY);

  //Stop
  digitalWrite(LEFT_MOTOR_IN1, LOW);
  digitalWrite(LEFT_MOTOR_IN2, LOW);

  digitalWrite(RIGHT_MOTOR_IN1, LOW);
  digitalWrite(RIGHT_MOTOR_IN2, LOW);


  Serial.println("Motors Test Done");

  delay(MOVE_DELAY);
}
void wifi_test() {

  //WiFi Test
  //Set the ESP32 to station mode
  WiFi.mode(WIFI_STA);

  // Connect to the WiFi network
  WiFi.begin(ssid, password);

  // Wait for connection
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  // Connection successful
  Serial.println("\nConnected to WiFi");
  Serial.print("IP Address: ");
  Serial.println(WiFi.localIP());

  // Print the signal strength (RSSI)
  Serial.print("Signal Strength (RSSI): ");
  Serial.print(WiFi.RSSI());
  Serial.println(" dBm");
  //End of WiFi test
}

void speaker_test() {
  I2SClass i2s;
  i2s.setPins(SPEAKER_BCLK, SPEAKER_WS, SPEAKER_DOUT);
  if (!i2s.begin(I2S_MODE_STD, 8000, I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO)) {
    Serial.println("MAX98357 initialization failed!");
  }

  pcm_wav_header_t *header = (pcm_wav_header_t *)start_recording_sound;
  if (header->fmt_chunk.audio_format != 1) {
    Serial.println("Audio format is not PCM!");
    // http.end();
    // return -1;
  }
  i2s.configureTX(header->fmt_chunk.sample_rate, (i2s_data_bit_width_t)header->fmt_chunk.bits_per_sample, (i2s_slot_mode_t)header->fmt_chunk.num_of_channels);
  uint32_t base_length = 44;
  for (int i = base_length; i < start_recording_sound_file_len;) {
    i2s.write(start_recording_sound + i, 4000);
    if ((start_recording_sound_file_len - i) < 4000) {
      i2s.write(start_recording_sound + i, (start_recording_sound_file_len - i));
    }
    i += 4000;
  }
  Serial.println("Speaker Test Done");
}

void camera_test() {
  camera_config_t config;
  config.ledc_channel = LEDC_CHANNEL_0;
  config.ledc_timer = LEDC_TIMER_0;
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
  config.frame_size = FRAMESIZE_QXGA;
  config.pixel_format = PIXFORMAT_JPEG;  // for streaming
  //config.pixel_format = PIXFORMAT_RGB565; // for face detection/recognition
  config.grab_mode = CAMERA_GRAB_WHEN_EMPTY;
  config.fb_location = CAMERA_FB_IN_PSRAM;
  config.jpeg_quality = 63;
  config.fb_count = 2;

  // if PSRAM IC present, init with UXGA resolution and higher JPEG quality
  //                      for larger pre-allocated frame buffer.
  if (config.pixel_format == PIXFORMAT_JPEG) {
    if (psramFound()) {
      config.jpeg_quality = 10;
      config.fb_count = 2;
      config.grab_mode = CAMERA_GRAB_LATEST;
    } else {
      // Limit the frame size when PSRAM is not available
      config.frame_size = FRAMESIZE_SVGA;
      config.fb_location = CAMERA_FB_IN_DRAM;
    }
  } else {
    // Best option for face detection/recognition
    config.frame_size = FRAMESIZE_240X240;
#if CONFIG_IDF_TARGET_ESP32S3
    config.fb_count = 2;
#endif
  }

  // camera init
  esp_err_t err = esp_camera_init(&config);
  if (err != ESP_OK) {
    Serial.printf("Camera Test Failed with error 0x%x", err);
    return;
  }

  Serial.println("Camera Test Passed");
}


void startRecording() {
  size_t sampleRate = I2S.rxSampleRate();
  uint16_t sampleWidth = (uint16_t)I2S.rxDataWidth();
  uint16_t numChannels = (uint16_t)I2S.rxSlotMode();

  wavBufferSize = 0;
  wavBuffer = (uint8_t *)malloc(PCM_WAV_HEADER_SIZE);
  if (wavBuffer == NULL) {
    log_e("Failed to allocate WAV buffer");
    return;
  }

  const pcm_wav_header_t wavHeader = PCM_WAV_HEADER_DEFAULT(0, sampleWidth, sampleRate, numChannels);
  memcpy(wavBuffer, &wavHeader, PCM_WAV_HEADER_SIZE);
  wavBufferSize = PCM_WAV_HEADER_SIZE;

  Serial.println("Start recording...");
  // isRecording = true;
}


void stopRecording() {
  // if (!isRecording) return;

  // isRecording = false;

  Serial.printf("Stop recording. Total recorded size: %u\n", wavBufferSize);

  pcm_wav_header_t *header = (pcm_wav_header_t *)wavBuffer;
  header->descriptor_chunk.chunk_size = (wavBufferSize) + sizeof(pcm_wav_header_t) - 8;
  header->data_chunk.subchunk_size = wavBufferSize - PCM_WAV_HEADER_SIZE;
  uint64_t avg_value = 0;
  for (int i = 0; i < wavBufferSize; i++) {
    // Serial.print(*(wavBuffer + i));
    // if((i % 10) == 0)
    // {
    //   Serial.println();
    // }
    avg_value += *(wavBuffer + i);
  }
  avg_value = (avg_value / wavBufferSize);
  Serial.print("avg value of I2S samples : ");
  Serial.println(avg_value);

  if (avg_value > 0) {
    Serial.println("MIC Test Passed");
  } else {
    Serial.print("MIC Test Failed");
  }


  // Serial.println("Start speech to text! ");

  // String txt = openAI_transcribe(wavBuffer, wavBufferSize);
  // // Serial.println("312");
  // Serial.println(txt);
  // free(wavBuffer);
  // if (txt != "Connection failed" && txt != "") {
  //   audio_transcripted_txt = parse_response_for_audio(txt);
  //   Serial.printf("SpeechToText Message: %s\n", audio_transcripted_txt.c_str());
  //   Serial.println("Start image Answering! ");
  //   txt = imageAnswering(audio_transcripted_txt);
  //   audio_transcripted_txt = "";
  //   if (txt != "") {
  //     // Serial.printf("imageAnswering Message:\n%s\n", txt.c_str());
  //     image_answer_txt = parse_response_for_image(txt);
  //     Serial.print("imageAnswering Message: ");
  //     Serial.println(image_answer_txt);
  //     Serial.println("Start text to audio! ");
  //     if (TextToSpeech(image_answer_txt) == -1) {
  //       Serial.println("Audio reception failed! ");
  //     }
  //     image_answer_txt = "";
  //   } else {
  //     Serial.println("imageAnswering failed!");
  //   }
  // } else {
  //   Serial.println("speech to text failed!");
  // }
}


void mic_test() {
  //Init I2S
  I2S.setPinsPdmRx(CLOCK_PIN, DATA_PIN);
  if (!I2S.begin(I2S_MODE_PDM_RX, SAMPLE_RATE, I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO)) {
    Serial.println("Failed to initialize I2S PDM RX");
  }

  startRecording();
  while (1) {

    // server.handleClient();

    // if (START_RECORDING == recording_state) {
    //   if (!isRecording) {
    //     // digitalWrite(LED_PIN, HIGH);
    //     startRecording();
    //   }
    // } else {
    //   if (isRecording) {
    //     // digitalWrite(LED_PIN, LOW);
    //     stopRecording();
    //   }
    // }
    // if (isRecording) {
    size_t bytesAvailable = I2S.available();
    if (bytesAvailable > 0) {
      uint8_t *newBuffer = (uint8_t *)realloc(wavBuffer, wavBufferSize + bytesAvailable);
      if (newBuffer == NULL) {
        log_e("Failed to reallocate WAV buffer");
        stopRecording();
        return;
      }
      wavBuffer = newBuffer;

      size_t bytesRead = I2S.readBytes((char *)(wavBuffer + wavBufferSize), bytesAvailable);
      wavBufferSize += bytesRead;
    }
    // }

    if (wavBufferSize > 4000) {
      stopRecording();
      break;
    }

    delay(10);
  }
}