/* Reads 8 active-low inputs every 10 ms and a level sender every 100 ms, and
   sends one CAN frame every 100 ms, or at once when an input changes. */
#include <string.h>

#include "bridge.h"
#include "driver/gpio.h"
#include "driver/twai.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "bridge";

#define TICK_MS      10
#define SEND_MS      100
#define SUPPLY_MV    3300                /* divider supply; measure it */
#define LEVEL_CH     ADC_CHANNEL_6       /* GPIO34 on the ESP32 */

/* Optocoupler outputs or switches to ground, all low when active. */
static const gpio_num_t IN[BRIDGE_INPUTS] = {
  GPIO_NUM_13, GPIO_NUM_14, GPIO_NUM_16, GPIO_NUM_17,
  GPIO_NUM_25, GPIO_NUM_26, GPIO_NUM_27, GPIO_NUM_33,
};

/* Example sender: 10 ohm full, 180 ohm empty, 220 ohm pull-up. */
static const level_cfg_t LEVEL = {
  .pullup_mohm = 220000, .full_mohm = 10000, .empty_mohm = 180000,
  .margin_mohm = 8000, .tau_ms = 5000,
};

static adc_oneshot_unit_handle_t s_adc;
static adc_cali_handle_t         s_cali;

static void inputs_init(void)
{
  gpio_config_t g = { .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE };
  for (unsigned i = 0; i < BRIDGE_INPUTS; i++) g.pin_bit_mask |= 1ULL << IN[i];
  ESP_ERROR_CHECK(gpio_config(&g));
}

static uint8_t inputs_read(void)
{
  uint8_t v = 0;
  for (unsigned i = 0; i < BRIDGE_INPUTS; i++)
    if (gpio_get_level(IN[i]) == 0) v |= (uint8_t)(1u << i);
  return v;
}

static void level_init(void)
{
  const adc_oneshot_unit_init_cfg_t u = { .unit_id = ADC_UNIT_1 };
  ESP_ERROR_CHECK(adc_oneshot_new_unit(&u, &s_adc));
  const adc_oneshot_chan_cfg_t ch = { .atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_12 };
  ESP_ERROR_CHECK(adc_oneshot_config_channel(s_adc, LEVEL_CH, &ch));
  const adc_cali_line_fitting_config_t cal = {
    .unit_id = ADC_UNIT_1, .atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_12,
  };
  ESP_ERROR_CHECK(adc_cali_create_scheme_line_fitting(&cal, &s_cali));
}

static uint32_t level_read_mv(void)
{
  int sum = 0;
  for (int i = 0; i < 16; i++)
  {
    int raw = 0;
    ESP_ERROR_CHECK(adc_oneshot_read(s_adc, LEVEL_CH, &raw));
    sum += raw;
  }
  int mv = 0;
  ESP_ERROR_CHECK(adc_cali_raw_to_voltage(s_cali, sum / 16, &mv));
  return mv > 0 ? (uint32_t)mv : 0u;
}

static void can_init(void)
{
#if CONFIG_BRIDGE_SELF_TEST
  const twai_mode_t mode = TWAI_MODE_NO_ACK;
#else
  const twai_mode_t mode = TWAI_MODE_NORMAL;
#endif
  const twai_general_config_t g = TWAI_GENERAL_CONFIG_DEFAULT(
      CONFIG_BRIDGE_CAN_TX_GPIO, CONFIG_BRIDGE_CAN_RX_GPIO, mode);
  const twai_timing_config_t t = TWAI_TIMING_CONFIG_500KBITS();
  const twai_filter_config_t f = TWAI_FILTER_CONFIG_ACCEPT_ALL();
  ESP_ERROR_CHECK(twai_driver_install(&g, &t, &f));
  ESP_ERROR_CHECK(twai_start());
}

/* Bus-off: recover, then start again once the controller has stopped. */
static void can_service(void)
{
  twai_status_info_t st;
  if (twai_get_status_info(&st) != ESP_OK) return;
  if (st.state == TWAI_STATE_BUS_OFF)
  {
    ESP_LOGW(TAG, "bus-off, recovering");
    twai_initiate_recovery();
  }
  else if (st.state == TWAI_STATE_STOPPED) twai_start();
}

static void can_send(const uint8_t data[BRIDGE_DLC])
{
  twai_message_t m = { .identifier = BRIDGE_CAN_ID, .data_length_code = BRIDGE_DLC };
#if CONFIG_BRIDGE_SELF_TEST
  m.self = 1;
#endif
  memcpy(m.data, data, BRIDGE_DLC);
  const esp_err_t e = twai_transmit(&m, 0);    /* never block the input scan */
  if (e != ESP_OK) ESP_LOGW(TAG, "send: %s", esp_err_to_name(e));

#if CONFIG_BRIDGE_SELF_TEST
  static unsigned ok, bad;
  twai_message_t r;
  if (twai_receive(&r, pdMS_TO_TICKS(5)) == ESP_OK && r.identifier == BRIDGE_CAN_ID &&
      r.data_length_code == BRIDGE_DLC && memcmp(r.data, data, BRIDGE_DLC) == 0) ok++;
  else bad++;
  if (data[7] % 10u == 0u)
    ESP_LOGI(TAG, "self test ok %u bad %u | in %02X flags %02X level %u",
             ok, bad, data[0], data[1], data[2]);
#endif
}

void app_main(void)
{
  inputs_init();
  level_init();
  can_init();

  debounce_t db = {0};
  level_t lvl = {0};
  level_fault_t fault = LEVEL_OPEN;
  uint8_t pct = BRIDGE_LEVEL_INVALID, sent = 0, counter = 0;
  unsigned since = SEND_MS;

  TickType_t wake = xTaskGetTickCount();
  for (;;)
  {
    const uint8_t in = debounce_step(&db, inputs_read(), TICK_MS);
    if (since >= SEND_MS || in != sent)
    {
      if (since >= SEND_MS)
      {
        const uint32_t r = level_mohm(LEVEL.pullup_mohm, level_read_mv(), SUPPLY_MV);
        fault = level_step(&lvl, &LEVEL, r, SEND_MS, &pct);
        since = 0;
        can_service();
      }
      uint8_t d[BRIDGE_DLC];
      frame_pack(d, in, fault, pct, counter++);
      can_send(d);
      sent = in;
    }
    since += TICK_MS;
    vTaskDelayUntil(&wake, pdMS_TO_TICKS(TICK_MS));
  }
}
