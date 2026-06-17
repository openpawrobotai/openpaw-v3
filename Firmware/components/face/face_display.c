#include "face_display.h"

#include <string.h>

#include "face_expressions.h"  // ported RGB expression frames (expr_joy_*)
#include "board_i2c.h"
#include "driver/i2c_master.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"

static const char *TAG = "face";

// Two ICs: left half at 0x50 (ADDR1/2=GND), right half at 0x5F (ADDR1/2=VCC).
#define IC_LEFT_ADDR   0x50
#define IC_RIGHT_ADDR  0x5F
#define I2C_HZ         400000
#define I2C_TMO_MS     100

// IS31FL3733 common registers (not paged).
#define REG_PSR        0xFD  // page select
#define REG_PSWL       0xFE  // page select write lock
#define PSWL_ENABLE    0xC5

// Pages.
#define PAGE_ONOFF     0x00  // LED on/off bitmap (24 bytes)
#define PAGE_PWM       0x01  // per-LED PWM (192 bytes)
#define PAGE_FUNC      0x03  // configuration / function

// Page-3 (function) register offsets.
#define REG_CR         0x00  // configuration
#define REG_GCC        0x01  // global current control
#define REG_SWPUR      0x0F  // SWy pull-up resistor
#define REG_CSPDR      0x10  // CSx pull-down resistor
#define REG_RESET      0x11  // read to reset
#define CR_SSD         0x01  // normal operation (clear software shutdown)
#define RESISTOR_32K   0x07

#define LED_BYTES      24    // 192 LEDs / 8 (on/off bitmap)
#define PWM_BYTES      192   // 16 CS * 12 SW

typedef struct {
    i2c_master_dev_handle_t dev;
    bool ok;
} face_ic_t;

static face_ic_t s_ic[2];           // [0] = left 0x50, [1] = right 0x5F
static uint8_t   s_buf[2][PWM_BYTES]; // PWM framebuffers
static bool      s_present = false;

// Pixel-to-hardware LUT (Zippy Display V1 layout): point = localX*8 + y ->
// {cs, sw_base}; the three RGB channels live at sw_base+0/+1/+2.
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

// A simple round open-eye (8x8, MSB = leftmost) used as the default face.
static const uint8_t EYE_OPEN[8] = {
    0b00111100,
    0b01111110,
    0b11111111,
    0b11111111,
    0b11111111,
    0b11111111,
    0b01111110,
    0b00111100,
};

// --- low-level register access -------------------------------------------

static esp_err_t wr(face_ic_t *ic, uint8_t reg, uint8_t val)
{
    uint8_t b[2] = { reg, val };
    return i2c_master_transmit(ic->dev, b, 2, I2C_TMO_MS);
}

// Write a contiguous block to registers starting at `reg` (single transaction).
static esp_err_t wr_block(face_ic_t *ic, uint8_t reg, const uint8_t *data, int len)
{
    static uint8_t tx[1 + PWM_BYTES];   // single-threaded use
    tx[0] = reg;
    memcpy(&tx[1], data, len);
    return i2c_master_transmit(ic->dev, tx, len + 1, I2C_TMO_MS);
}

static esp_err_t select_page(face_ic_t *ic, uint8_t page)
{
    esp_err_t e = wr(ic, REG_PSWL, PSWL_ENABLE);
    if (e == ESP_OK) e = wr(ic, REG_PSR, page);
    return e;
}

static esp_err_t paged_wr(face_ic_t *ic, uint8_t page, uint8_t reg, uint8_t val)
{
    esp_err_t e = select_page(ic, page);
    if (e == ESP_OK) e = wr(ic, reg, val);
    return e;
}

static esp_err_t paged_block(face_ic_t *ic, uint8_t page, uint8_t reg,
                             const uint8_t *data, int len)
{
    esp_err_t e = select_page(ic, page);
    if (e == ESP_OK) e = wr_block(ic, reg, data, len);
    return e;
}

static bool ic_init(face_ic_t *ic, uint8_t brightness)
{
    uint8_t zeros[LED_BYTES]; memset(zeros, 0x00, sizeof(zeros));
    uint8_t ones[LED_BYTES];  memset(ones, 0xFF, sizeof(ones));

    // Reset: read the page-3 reset register.
    if (select_page(ic, PAGE_FUNC) != ESP_OK) return false;
    uint8_t reset_reg = REG_RESET, tmp = 0;
    if (i2c_master_transmit_receive(ic->dev, &reset_reg, 1, &tmp, 1, I2C_TMO_MS) != ESP_OK) {
        return false;
    }
    vTaskDelay(pdMS_TO_TICKS(5));

    if (paged_wr(ic, PAGE_FUNC, REG_CR, CR_SSD) != ESP_OK) return false; // normal op
    paged_block(ic, PAGE_ONOFF, 0x00, zeros, LED_BYTES);                 // all off
    paged_wr(ic, PAGE_FUNC, REG_SWPUR, RESISTOR_32K);                    // deghost
    paged_wr(ic, PAGE_FUNC, REG_CSPDR, RESISTOR_32K);
    vTaskDelay(pdMS_TO_TICKS(5));
    paged_block(ic, PAGE_ONOFF, 0x00, ones, LED_BYTES);                  // enable all
    paged_wr(ic, PAGE_FUNC, REG_GCC, brightness);                        // brightness
    return true;
}

// --- public API ------------------------------------------------------------

bool face_init(uint8_t brightness)
{
    i2c_master_bus_handle_t bus = board_i2c_bus();
    if (!bus) { ESP_LOGE(TAG, "no I2C bus"); return false; }

    const uint8_t addrs[2] = { IC_LEFT_ADDR, IC_RIGHT_ADDR };
    s_present = true;
    for (int i = 0; i < 2; i++) {
        i2c_device_config_t dc = {
            .dev_addr_length = I2C_ADDR_BIT_LEN_7,
            .device_address  = addrs[i],
            .scl_speed_hz    = I2C_HZ,
        };
        if (i2c_master_bus_add_device(bus, &dc, &s_ic[i].dev) != ESP_OK) {
            ESP_LOGE(TAG, "add device 0x%02x failed", addrs[i]);
            s_ic[i].ok = false; s_present = false; continue;
        }
        if (i2c_master_probe(bus, addrs[i], 50) != ESP_OK) {
            ESP_LOGW(TAG, "IS31FL3733 0x%02x not responding", addrs[i]);
            s_ic[i].ok = false; s_present = false; continue;
        }
        s_ic[i].ok = ic_init(&s_ic[i], brightness);
        if (!s_ic[i].ok) s_present = false;
        ESP_LOGI(TAG, "IS31FL3733 0x%02x %s", addrs[i], s_ic[i].ok ? "ready" : "init failed");
    }

    face_clear();
    face_show();
    return s_present;
}

bool face_present(void) { return s_present; }

void face_set_brightness(uint8_t value)
{
    for (int i = 0; i < 2; i++)
        if (s_ic[i].ok) paged_wr(&s_ic[i], PAGE_FUNC, REG_GCC, value);
}

void face_clear(void) { memset(s_buf, 0, sizeof(s_buf)); }

void face_set_pixel(int x, int y, uint8_t r, uint8_t g, uint8_t b)
{
    if (x < 0 || x >= 16 || y < 0 || y >= 8) return;

    int half = 0, localX = x;
    if (x >= 8) { half = 1; localX = x - 8; }

    int point   = localX * 8 + y;
    int cs      = PIXEL_LUT[point][0];
    int sw_base = PIXEL_LUT[point][1];
    cs = (cs >= 8) ? (15 - cs) + 8 : 7 - cs;   // CS mirroring (PCB layout)

    uint8_t *buf = s_buf[half];
    buf[(sw_base + 0) * 16 + cs] = r;
    buf[(sw_base + 1) * 16 + cs] = g;
    buf[(sw_base + 2) * 16 + cs] = b;
}

void face_fill(uint8_t r, uint8_t g, uint8_t b)
{
    for (int x = 0; x < 16; x++)
        for (int y = 0; y < 8; y++)
            face_set_pixel(x, y, r, g, b);
}

void face_show(void)
{
    for (int i = 0; i < 2; i++) {
        if (!s_ic[i].ok) continue;
        paged_block(&s_ic[i], PAGE_PWM, 0x00, s_buf[i], PWM_BYTES);
    }
}

void face_draw_eyes(const uint8_t *left_eye, const uint8_t *right_eye,
                    uint8_t r, uint8_t g, uint8_t b)
{
    face_clear();
    for (int row = 0; row < 8; row++) {
        uint8_t lb = left_eye  ? left_eye[row]  : 0;
        uint8_t rb = right_eye ? right_eye[row] : 0;
        for (int col = 0; col < 8; col++) {
            // bitmap row -> x (vertical), col -> y (horizontal)
            if (lb & (0x80 >> col)) face_set_pixel(0 + row, col, r, g, b);
            if (rb & (0x80 >> col)) face_set_pixel(8 + row, col, r, g, b);
        }
    }
    face_show();
}

void face_draw_rgb_frame(const uint8_t *data)
{
    // The designer stores frames as x=left→right, y=top→bottom; the panel is
    // rotated 90°, so transpose + horizontal-flip within each 8x8 eye block.
    face_clear();
    for (int y = 0; y < 8; y++) {
        for (int x = 0; x < 16; x++) {
            int i = (y * 16 + x) * 3;
            uint8_t r = data[i], g = data[i + 1], b = data[i + 2];
            if (r || g || b) {
                int eye_offset = (x < 8) ? 0 : 8;
                int lx = x - eye_offset;
                face_set_pixel(eye_offset + y, 7 - lx, r, g, b);
            }
        }
    }
    face_show();
}

bool face_show_expression(const char *name)
{
    if (!name) return false;
    const uint8_t *f = NULL;
    if      (!strcmp(name, "center") || !strcmp(name, "neutral")) f = expr_joy_center;
    else if (!strcmp(name, "up"))                                 f = expr_joy_up;
    else if (!strcmp(name, "down"))                               f = expr_joy_down;
    else if (!strcmp(name, "left"))                               f = expr_joy_left;
    else if (!strcmp(name, "right"))                              f = expr_joy_right;
    else if (!strcmp(name, "happy") || !strcmp(name, "bliss"))    f = expr_joy_bliss;
    else if (!strcmp(name, "heart") || !strcmp(name, "love"))     f = expr_joy_heart;
    if (!f) return false;
    face_draw_rgb_frame(f);
    return true;
}

void face_selftest(void)
{
    if (!s_present) return;
    const uint8_t c[3][3] = { {255, 0, 0}, {0, 255, 0}, {0, 0, 255} };
    for (int i = 0; i < 3; i++) {
        face_fill(c[i][0], c[i][1], c[i][2]);
        face_show();
        vTaskDelay(pdMS_TO_TICKS(250));
    }
    face_draw_eyes(EYE_OPEN, EYE_OPEN, 0, 200, 220);  // settle on cyan eyes
}
