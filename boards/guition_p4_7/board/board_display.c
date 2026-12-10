/*
 * BSP display — JD9165 1024x600 MIPI-DSI panel (2 lanes), landscape, double-buffered DPI.
 * V1 panel: init table and timing from the ESP32_P4_Internet_Radio project.
 * 2026 "New Panel" (every v3-chip board, some v1 ones; detect_panel): table and timing from Guition's
 * JC1060P470C_I_W_Y New_Panel demo (esp_lcd_jd9165.c), as EspControl uses them, plus COLMOD 0x55
 * (without it: faint vertical lines; 0x77 gives a flickering bottom edge). The V1 settings on it
 * give a white screen with a vertical noise band.
 */
#include "board_internal.h"
#include "board_pins.h"

#include <string.h>
#include "esp_log.h"
#include "esp_timer.h"
#include <stdio.h>
#include "esp_system.h"
#include "esp_attr.h"
#include "esp_check.h"
#include "esp_cache.h"
#include "esp_ldo_regulator.h"
#include "esp_lcd_mipi_dsi.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_jd9165.h"
#include "driver/ledc.h"
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char *TAG = "bsp_disp";

#define NUM_FBS 2

#define CMD(c, ...) { (c), (uint8_t[]){ __VA_ARGS__ }, sizeof((uint8_t[]){ __VA_ARGS__ }), 0 }
#define CMD_DELAY(c, ms) { (c), (uint8_t[]){ 0x00 }, 0, (ms) }

static const jd9165_lcd_init_cmd_t s_init_new[] = {
    CMD(0x30, 0x00), CMD(0xF7, 0x49, 0x61, 0x02, 0x00), CMD(0x30, 0x01), CMD(0x04, 0x0C), CMD(0x05, 0x08),
    CMD(0x0B, 0x11), CMD(0x20, 0x04), CMD(0x1F, 0x05), CMD(0x23, 0x38), CMD(0x28, 0x18), CMD(0x29, 0x29),
    CMD(0x2A, 0x01), CMD(0x2B, 0x29), CMD(0x2C, 0x01),
    CMD(0x30, 0x02), CMD(0x00, 0x05), CMD(0x01, 0x22), CMD(0x02, 0x08), CMD(0x03, 0x12), CMD(0x04, 0x16),
    CMD(0x05, 0x64), CMD(0x06, 0x00), CMD(0x07, 0x00), CMD(0x08, 0x78), CMD(0x09, 0x00), CMD(0x0A, 0x04),
    CMD(0x0B, 0x16, 0x17, 0x0B, 0x0D, 0x0D, 0x0D, 0x11, 0x10, 0x07, 0x07, 0x09),
    CMD(0x0C, 0x09, 0x1E, 0x1E, 0x1C, 0x1C, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D),
    CMD(0x0D, 0x0A, 0x05, 0x0B, 0x0D, 0x0D, 0x0D, 0x11, 0x10, 0x06, 0x06, 0x08),
    CMD(0x0E, 0x08, 0x1F, 0x1F, 0x1D, 0x1D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D),
    CMD(0x0F, 0x0A, 0x05, 0x0D, 0x0B, 0x0D, 0x0D, 0x11, 0x10, 0x1D, 0x1D, 0x1F),
    CMD(0x10, 0x1F, 0x08, 0x08, 0x06, 0x06, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D),
    CMD(0x11, 0x16, 0x17, 0x0D, 0x0B, 0x0D, 0x0D, 0x11, 0x10, 0x1C, 0x1C, 0x1E),
    CMD(0x12, 0x1E, 0x09, 0x09, 0x07, 0x07, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D),
    CMD(0x13, 0x00, 0x00, 0x00, 0x00), CMD(0x14, 0x00, 0x00, 0x41, 0x41), CMD(0x15, 0x00, 0x00, 0x00, 0x00),
    CMD(0x17, 0x00), CMD(0x18, 0x85), CMD(0x19, 0x06, 0x09), CMD(0x1A, 0x05, 0x08), CMD(0x1B, 0x0A, 0x04),
    CMD(0x26, 0x00), CMD(0x27, 0x00),
    CMD(0x30, 0x06),
    CMD(0x12, 0x3F, 0x25, 0x27, 0x35, 0x1D, 0x1B, 0x1B, 0x1A, 0x18, 0x0A, 0x2A, 0x21, 0x19, 0x30),
    CMD(0x13, 0x3F, 0x26, 0x27, 0x35, 0x1E, 0x1C, 0x1C, 0x1A, 0x18, 0x0B, 0x2A, 0x21, 0x19, 0x30),
    CMD(0x30, 0x0A), CMD(0x02, 0x4F), CMD(0x0B, 0x40), CMD(0x30, 0x0D), CMD(0x0D, 0x04), CMD(0x10, 0x05),
    CMD(0x11, 0x0C), CMD(0x12, 0x05), CMD(0x13, 0x0C), CMD(0x30, 0x00),
    CMD(0x3A, 0x55),        /* COLMOD 16-bit, as the RGB565 link: without it faint vertical lines; EspControl sends one too */
    CMD_DELAY(0x11, 120),   /* SLPOUT */
    CMD_DELAY(0x29, 20),    /* DISPON */
};

static const jd9165_lcd_init_cmd_t s_init_v1[] = {
    CMD(0x30, 0x00), CMD(0xF7, 0x49, 0x61, 0x02, 0x00), CMD(0x30, 0x01), CMD(0x04, 0x0C), CMD(0x05, 0x00),
    CMD(0x06, 0x00), CMD(0x0B, 0x11), CMD(0x17, 0x00), CMD(0x20, 0x04), CMD(0x1F, 0x05), CMD(0x23, 0x00),
    CMD(0x25, 0x19), CMD(0x28, 0x18), CMD(0x29, 0x04), CMD(0x2A, 0x01), CMD(0x2B, 0x04), CMD(0x2C, 0x01),
    CMD(0x30, 0x02), CMD(0x01, 0x22), CMD(0x03, 0x12), CMD(0x04, 0x00), CMD(0x05, 0x64), CMD(0x0A, 0x08),
    CMD(0x0B, 0x0A, 0x1A, 0x0B, 0x0D, 0x0D, 0x11, 0x10, 0x06, 0x08, 0x1F, 0x1D),
    CMD(0x0C, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D),
    CMD(0x0D, 0x16, 0x1B, 0x0B, 0x0D, 0x0D, 0x11, 0x10, 0x07, 0x09, 0x1E, 0x1C),
    CMD(0x0E, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D),
    CMD(0x0F, 0x16, 0x1B, 0x0D, 0x0B, 0x0D, 0x11, 0x10, 0x1C, 0x1E, 0x09, 0x07),
    CMD(0x10, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D),
    CMD(0x11, 0x0A, 0x1A, 0x0D, 0x0B, 0x0D, 0x11, 0x10, 0x1D, 0x1F, 0x08, 0x06),
    CMD(0x12, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D),
    CMD(0x14, 0x00, 0x00, 0x11, 0x11), CMD(0x18, 0x99), CMD(0x30, 0x06),
    CMD(0x12, 0x36, 0x2C, 0x2E, 0x3C, 0x38, 0x35, 0x35, 0x32, 0x2E, 0x1D, 0x2B, 0x21, 0x16, 0x29),
    CMD(0x13, 0x36, 0x2C, 0x2E, 0x3C, 0x38, 0x35, 0x35, 0x32, 0x2E, 0x1D, 0x2B, 0x21, 0x16, 0x29),
    CMD(0x30, 0x0A), CMD(0x02, 0x4F), CMD(0x0B, 0x40), CMD(0x12, 0x3E), CMD(0x13, 0x78), CMD(0x30, 0x0D),
    CMD(0x0D, 0x04), CMD(0x10, 0x0C), CMD(0x11, 0x0C), CMD(0x12, 0x0C), CMD(0x13, 0x0C), CMD(0x30, 0x00),
    CMD(0x3A, 0x55),        /* COLMOD 16-bit, as ESPHome sends: some V1 panels show vertical streaks without it (#119) */
    CMD_DELAY(0x20, 0),     /* TEST 119b: INVOFF, as ESPHome sends */
    CMD_DELAY(0x11, 120),   /* SLPOUT */
    CMD_DELAY(0x29, 20),    /* DISPON */
};

typedef struct {
    const char *name;
    const jd9165_lcd_init_cmd_t *init;
    size_t n_init;
    int rst_gpio;
    int pclk_mhz, hpw, hbp, hfp, vpw, vbp, vfp;
} panel_t;

static const panel_t k_panel_v1 __attribute__((unused)) = {   /* v3 builds: never detected */
    "V1", s_init_v1, sizeof(s_init_v1) / sizeof(s_init_v1[0]), BOARD_LCD_RST_GPIO_V1,
    54, 20, 160, 160, 10, 23, 12,     /* hsync pulse 20, as ESPHome configs for this board use (#119) */
};
static const panel_t k_panel_new = {
    "new", s_init_new, sizeof(s_init_new) / sizeof(s_init_new[0]), BOARD_LCD_RST_GPIO_NEW,
    52, 24, 136, 160, 2, 21, 12,
};

static esp_lcd_panel_handle_t s_panel;
static uint16_t *s_fbs[NUM_FBS];
static int s_visible;
static volatile bool s_flip_pending;
static volatile bool s_scan_off;       /* bsp_display_scanout(false) */
static int s_backlight = 100;
static SemaphoreHandle_t s_vsync;

static bool IRAM_ATTR on_refresh_done(esp_lcd_panel_handle_t panel, esp_lcd_dpi_panel_event_data_t *edata,
                                      void *user_ctx)
{
    BaseType_t woken = pdFALSE;
    xSemaphoreGiveFromISR(s_vsync, &woken);
    return woken == pdTRUE;
}

static void backlight_init(void)
{
    ledc_timer_config_t t = {
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .duty_resolution = LEDC_TIMER_10_BIT,
        .timer_num = LEDC_TIMER_0,
        .freq_hz = 20000,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    ledc_timer_config(&t);
    ledc_channel_config_t c = {
        .gpio_num = BOARD_LCD_BL_GPIO,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = LEDC_CHANNEL_0,
        .timer_sel = LEDC_TIMER_0,
        .duty = 0,
    };
    ledc_channel_config(&c);
}

/*
 * Which panel: both are JD9165s and read the same (zero) IDs, but they reset on different pins: the V1
 * panel on GPIO 27, the 2026 "New Panel" on GPIO 0. With GPIO 0 held low the new panel stops answering
 * (Read Display ID times out); the V1 panel keeps answering. A v1.x-chip board can have either; the
 * v3.x-chip boards (BOARD_CHIP_V3) all have the new one.
 */
static bool s_is_y;
static bool s_gpio0_quiet;     /* TEST 119i */

bool board_is_y(void)
{
    return s_is_y;
}

/* TEST 119j: dump the panel's registers before its init table, to find one that tells the V1 panel and the
 * 2026 panel apart. Reads only, plus the page selects (0x30) and the unlock (0xF7) every init table sends first;
 * page 0 is selected again at the end. "--" = no answer. */
static void dump_panel_regs(esp_lcd_panel_io_handle_t io)
{
    static const uint8_t dcs[] = { 0x04, 0x05, 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F, 0x45, 0x52, 0x54, 0x56,
                                   0x5F, 0xA1, 0xA8, 0xDA, 0xDB, 0xDC };
    char line[200];
    uint8_t v[4];
    int n = 0;
    int64_t t0 = esp_timer_get_time();
    esp_log_level_set("lcd.dsi", ESP_LOG_NONE);
    for (size_t i = 0; i < sizeof(dcs); i++) {
        memset(v, 0, sizeof(v));
        esp_err_t e = esp_lcd_panel_io_rx_param(io, dcs[i], v, 4);
        if (e == ESP_OK) n += snprintf(line + n, sizeof(line) - n, " %02X=%02X%02X%02X%02X", dcs[i], v[0], v[1], v[2], v[3]);
        else n += snprintf(line + n, sizeof(line) - n, " %02X=--", dcs[i]);
        if (n > 150 || i + 1 == sizeof(dcs)) { ESP_LOGW(TAG, "TEST119j: dcs%s", line); n = 0; }
    }
    uint8_t unlock[4] = { 0x49, 0x61, 0x02, 0x00 }, pg;
    pg = 0x00; esp_lcd_panel_io_tx_param(io, 0x30, &pg, 1);
    esp_lcd_panel_io_tx_param(io, 0xF7, unlock, 4);
    for (int page = 1; page <= 0x0F; page++) {
        pg = page; esp_lcd_panel_io_tx_param(io, 0x30, &pg, 1);
        for (int half = 0; half < 2; half++) {
            n = 0;
            for (int r = half * 32; r < half * 32 + 32; r++) {
                v[0] = 0;
                if (esp_lcd_panel_io_rx_param(io, r, v, 1) == ESP_OK) n += snprintf(line + n, sizeof(line) - n, " %02X", v[0]);
                else n += snprintf(line + n, sizeof(line) - n, " --");
            }
            ESP_LOGW(TAG, "TEST119j: p%02X r%02X:%s", page, half * 32, line);
        }
    }
    pg = 0x00; esp_lcd_panel_io_tx_param(io, 0x30, &pg, 1);
    esp_log_level_set("lcd.dsi", ESP_LOG_INFO);
    ESP_LOGW(TAG, "TEST119j: dump took %d ms", (int)((esp_timer_get_time() - t0) / 1000));
}

static const panel_t *detect_panel(esp_lcd_panel_io_handle_t io)
{
#ifdef BOARD_CHIP_V3
    {   /* TEST 119j: the dump on v3 boards too (reset pin high and a pause first, as the v1.x path does) */
        gpio_config_t rc = { .pin_bit_mask = 1ULL << BOARD_LCD_RST_GPIO_NEW, .mode = GPIO_MODE_OUTPUT };
        gpio_config(&rc);
        gpio_set_level(BOARD_LCD_RST_GPIO_NEW, 1);
        vTaskDelay(pdMS_TO_TICKS(150));
        ESP_LOGW(TAG, "TEST119j: v3 board, reset reason %d", (int)esp_reset_reason());
        dump_panel_regs(io);
    }
    return &k_panel_new;
#else
    /* Both reset pins high, then a pause: the panel needs it before its table, after a warm restart
     * too (it stays blank otherwise). gpio_config, not just set_direction: GPIO 0 is an LP pin. */
    const int pins[2] = { BOARD_LCD_RST_GPIO_V1, BOARD_LCD_RST_GPIO_NEW };
    for (int i = 0; i < 2; i++) gpio_reset_pin(pins[i]);
    gpio_config_t rc = { .pin_bit_mask = (1ULL << pins[0]) | (1ULL << pins[1]), .mode = GPIO_MODE_OUTPUT };
    gpio_config(&rc);
    for (int i = 0; i < 2; i++) gpio_set_level(pins[i], 1);
    vTaskDelay(pdMS_TO_TICKS(150));
    /* After a software restart the running panel keeps answering even with its reset held low, so
     * only a power-on detects; other resets reuse the answer kept in RTC memory */
    static RTC_NOINIT_ATTR uint32_t s_detected;
    if (0 && esp_reset_reason() != ESP_RST_POWERON && (s_detected & ~1u) == 0x9165A5A0u) {   /* TEST 119b: always */
        const panel_t *pn = (s_detected & 1) ? &k_panel_new : &k_panel_v1;
        gpio_reset_pin(pn == &k_panel_new ? BOARD_LCD_RST_GPIO_V1 : BOARD_LCD_RST_GPIO_NEW);
        return pn;
    }
    uint8_t id[3] = { 0 };
    const panel_t *pn = &k_panel_v1;
    /* TEST 119b: report what detection sees, then use V1 regardless; GPIO 5 pulsed as panel reset (ESPHome) */
    {
        esp_err_t a = esp_lcd_panel_io_rx_param(io, 0x04, id, 3);
        ESP_LOGW(TAG, "TEST119f: ID read with both resets high: %s %02X %02X %02X", esp_err_to_name(a), id[0], id[1], id[2]);
        gpio_set_level(BOARD_LCD_RST_GPIO_NEW, 0);
        vTaskDelay(pdMS_TO_TICKS(20));
        esp_log_level_set("lcd.dsi", ESP_LOG_NONE);
        esp_err_t b = esp_lcd_panel_io_rx_param(io, 0x04, id, 3);
        s_gpio0_quiet = b != ESP_OK;    /* TEST 119i: the Y board (amp GPIO 11, mic 48) even with the V1 table */
        esp_log_level_set("lcd.dsi", ESP_LOG_INFO);
        gpio_set_level(BOARD_LCD_RST_GPIO_NEW, 1);
        ESP_LOGW(TAG, "TEST119f: ID read with GPIO 0 low: %s -> normal detection would pick %s", esp_err_to_name(b),
                 a != ESP_OK ? "V1 (no answer)" : b != ESP_OK ? "new" : "V1");
        /* TEST 119f: does holding GPIO 27, then GPIO 5 (open drain, low only), silence the panel? */
        esp_log_level_set("lcd.dsi", ESP_LOG_NONE);
        gpio_set_level(BOARD_LCD_RST_GPIO_V1, 0);
        vTaskDelay(pdMS_TO_TICKS(20));
        esp_err_t c = esp_lcd_panel_io_rx_param(io, 0x04, id, 3);
        gpio_set_level(BOARD_LCD_RST_GPIO_V1, 1);
        vTaskDelay(pdMS_TO_TICKS(120));
        gpio_set_level(5, 1);
        gpio_config_t p5 = { .pin_bit_mask = 1ULL << 5, .mode = GPIO_MODE_OUTPUT_OD, .pull_up_en = GPIO_PULLUP_ENABLE };
        gpio_config(&p5);
        gpio_set_level(5, 0);
        vTaskDelay(pdMS_TO_TICKS(20));
        esp_err_t d = esp_lcd_panel_io_rx_param(io, 0x04, id, 3);
        gpio_set_level(5, 1);
        gpio_reset_pin(5);
        vTaskDelay(pdMS_TO_TICKS(120));
        esp_log_level_set("lcd.dsi", ESP_LOG_INFO);
        ESP_LOGW(TAG, "TEST119f: reset reason %d; ID read with GPIO 27 low: %s; with GPIO 5 low: %s",
                 (int)esp_reset_reason(), esp_err_to_name(c), esp_err_to_name(d));
        gpio_reset_pin(BOARD_LCD_RST_GPIO_NEW);
        /* GPIO 5 is only a guess (ESPHome's config for this board): open drain, low for 20 ms, then given
         * back as an input. It never drives the pin high, so nothing else on it can be shorted to 3.3 V */
        gpio_set_level(5, 1);                                  /* released before it becomes an output */
        gpio_config_t g5 = { .pin_bit_mask = 1ULL << 5, .mode = GPIO_MODE_OUTPUT_OD, .pull_up_en = GPIO_PULLUP_ENABLE };
        gpio_config(&g5);
        gpio_set_level(5, 0);
        vTaskDelay(pdMS_TO_TICKS(20));
        gpio_set_level(5, 1);
        gpio_reset_pin(5);                                     /* input again (with its default pull-up) */
        vTaskDelay(pdMS_TO_TICKS(150));
        ESP_LOGW(TAG, "TEST119f: GPIO 5 reset pulsed; using V1 settings");
        dump_panel_regs(io);    /* TEST 119j */
        s_detected = 0x9165A5A0u;
        return &k_panel_v1;
    }
    if (esp_lcd_panel_io_rx_param(io, 0x04, id, 3) != ESP_OK) {
        ESP_LOGW(TAG, "panel does not answer: V1 settings");
    } else {
        gpio_set_level(BOARD_LCD_RST_GPIO_NEW, 0);
        vTaskDelay(pdMS_TO_TICKS(20));
        esp_log_level_set("lcd.dsi", ESP_LOG_NONE);     /* the timeout is the answer here */
        if (esp_lcd_panel_io_rx_param(io, 0x04, id, 3) != ESP_OK) pn = &k_panel_new;
        esp_log_level_set("lcd.dsi", ESP_LOG_INFO);
        gpio_set_level(BOARD_LCD_RST_GPIO_NEW, 1);
    }
    gpio_reset_pin(pn == &k_panel_new ? BOARD_LCD_RST_GPIO_V1 : BOARD_LCD_RST_GPIO_NEW);   /* not ours */
    s_detected = 0x9165A5A0u | (pn == &k_panel_new);
    return pn;
#endif
}

esp_err_t bsp_display_init(void)
{
    if (s_panel) return ESP_OK;
    backlight_init();

    /* MIPI D-PHY power */
    esp_ldo_channel_handle_t ldo = NULL;
    esp_ldo_channel_config_t ldo_cfg = { .chan_id = BOARD_DSI_PHY_LDO_CHAN, .voltage_mv = BOARD_DSI_PHY_LDO_MV };
    ESP_RETURN_ON_ERROR(esp_ldo_acquire_channel(&ldo_cfg, &ldo), TAG, "DSI PHY LDO");

    esp_lcd_dsi_bus_handle_t bus;
    esp_lcd_dsi_bus_config_t bus_cfg = JD9165_PANEL_BUS_DSI_2CH_CONFIG();
    bus_cfg.lane_bit_rate_mbps = 750;           /* both panels */
    ESP_RETURN_ON_ERROR(esp_lcd_new_dsi_bus(&bus_cfg, &bus), TAG, "DSI bus");

    esp_lcd_panel_io_handle_t io;
    esp_lcd_dbi_io_config_t dbi_cfg = JD9165_PANEL_IO_DBI_CONFIG();
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_dbi(bus, &dbi_cfg, &io), TAG, "DBI io");

    const panel_t *pn = detect_panel(io);
    s_is_y = pn == &k_panel_new || s_gpio0_quiet;
    esp_lcd_dpi_panel_config_t dpi_cfg = {
        .dpi_clk_src = MIPI_DSI_DPI_CLK_SRC_DEFAULT,
        .dpi_clock_freq_mhz = pn->pclk_mhz,
        .virtual_channel = 0,
        .pixel_format = LCD_COLOR_PIXEL_FORMAT_RGB565,
        .num_fbs = NUM_FBS,
        .video_timing = {
            .h_size = BOARD_LCD_H_RES,
            .v_size = BOARD_LCD_V_RES,
            .hsync_pulse_width = pn->hpw,
            .hsync_back_porch = pn->hbp,
            .hsync_front_porch = pn->hfp,
            .vsync_pulse_width = pn->vpw,
            .vsync_back_porch = pn->vbp,
            .vsync_front_porch = pn->vfp,
        },
    };
    jd9165_vendor_config_t vendor = {
        .init_cmds = pn->init,
        .init_cmds_size = pn->n_init,
        .mipi_config = { .dsi_bus = bus, .dpi_config = &dpi_cfg },
    };
    esp_lcd_panel_dev_config_t dev_cfg = {
        .reset_gpio_num = pn->rst_gpio,
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
        .bits_per_pixel = 16,
        .vendor_config = &vendor,
    };
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_jd9165(io, &dev_cfg, &s_panel), TAG, "panel");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_reset(s_panel), TAG, "reset");
    vTaskDelay(pdMS_TO_TICKS(120));     /* JD9165 needs 120 ms after reset before the init table */
    ESP_RETURN_ON_ERROR(esp_lcd_panel_init(s_panel), TAG, "init");

    void *fb0 = NULL, *fb1 = NULL;
    ESP_RETURN_ON_ERROR(esp_lcd_dpi_panel_get_frame_buffer(s_panel, NUM_FBS, &fb0, &fb1), TAG, "fbs");
    s_fbs[0] = fb0;
#if NUM_FBS > 1
    s_fbs[1] = fb1;
#endif

    s_vsync = xSemaphoreCreateBinary();
    esp_lcd_dpi_panel_event_callbacks_t cbs = { .on_refresh_done = on_refresh_done };
    esp_lcd_dpi_panel_register_event_callbacks(s_panel, &cbs, NULL);

    /* Black in both buffers before the backlight comes on (no white flash) */
    size_t bytes = BOARD_LCD_H_RES * BOARD_LCD_V_RES * 2;
    for (int i = 0; i < NUM_FBS; i++) {
        memset(s_fbs[i], 0, bytes);
        esp_cache_msync(s_fbs[i], bytes, ESP_CACHE_MSYNC_FLAG_DIR_C2M);
    }
    bsp_display_show(0);
    bsp_display_backlight(100);
    board_set_cap(BSP_CAP_DISPLAY);

    ESP_LOGI(TAG, "JD9165 %dx%d (%s panel) up, fb0=%p fb1=%p", BOARD_LCD_H_RES, BOARD_LCD_V_RES,
             pn->name,
             fb0, fb1);
    return ESP_OK;
}

int bsp_display_fb_count(void)
{
    return s_panel ? NUM_FBS : 0;
}

uint16_t *bsp_display_fb(int index)
{
    return (s_panel && index >= 0 && index < NUM_FBS) ? s_fbs[index] : NULL;
}

esp_err_t bsp_display_show(int index)
{
    if (!s_panel || index < 0 || index >= NUM_FBS) return ESP_ERR_INVALID_ARG;
    /* Passing one of the driver's own framebuffers makes it switch scan-out to
     * that buffer (after a cache write-back) instead of copying. */
    esp_err_t err = esp_lcd_panel_draw_bitmap(s_panel, 0, 0, BOARD_LCD_H_RES, BOARD_LCD_V_RES, s_fbs[index]);
    if (err == ESP_OK) {
        s_visible = index;
        xSemaphoreTake(s_vsync, 0);
        s_flip_pending = true;
    }
    return err;
}

bool bsp_display_wait_flip(uint32_t timeout_ms)
{
    if (s_scan_off) s_flip_pending = false;     /* nothing is scanned out */
    if (!s_flip_pending) return true;
    bool ok = xSemaphoreTake(s_vsync, pdMS_TO_TICKS(timeout_ms)) == pdTRUE;
    if (ok) s_flip_pending = false;
    return ok;
}

int bsp_display_visible(void)
{
    return s_visible;
}

bool bsp_display_wait_vsync(uint32_t timeout_ms)
{
    if (!s_vsync) return false;
    if (s_scan_off) {
        vTaskDelay(pdMS_TO_TICKS(16));
        return true;
    }
    xSemaphoreTake(s_vsync, 0);     /* drop a stale edge */
    return xSemaphoreTake(s_vsync, pdMS_TO_TICKS(timeout_ms)) == pdTRUE;
}

void bsp_display_backlight(int percent)
{
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    s_backlight = percent;
    if (s_scan_off) return;                     /* comes back with the scan-out */
    ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, 1023 * percent / 100);
    ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
}

/* The DSI host's pattern generator takes over and the bridge stops pulling pixels, so the frame DMA
 * stops reading PSRAM; turning it back on resumes the frame buffers. Backlight off meanwhile. */
esp_err_t bsp_display_scanout(bool on)
{
    if (!s_panel) return ESP_ERR_INVALID_STATE;
    if (on != s_scan_off) return ESP_OK;
    if (!on) {
        int bl = s_backlight;
        bsp_display_backlight(0);
        s_backlight = bl;
        s_scan_off = true;
        return esp_lcd_dpi_panel_set_pattern(s_panel, MIPI_DSI_PATTERN_BAR_HORIZONTAL);
    }
    esp_err_t e = esp_lcd_dpi_panel_set_pattern(s_panel, MIPI_DSI_PATTERN_NONE);
    s_scan_off = false;
    xSemaphoreTake(s_vsync, 0);
    bsp_display_backlight(s_backlight);
    return e;
}
