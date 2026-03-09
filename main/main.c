#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <math.h>
#include <unistd.h>
#include "esp_err.h"
#include "esp_rom_sys.h"
#include "freertos/FreeRTOS.h"
#include "freertos/projdefs.h"
#include "freertos/task.h"
#include "esp_adc/adc_oneshot.h"
#include "driver/uart.h"
#include "driver/i2c.h"
#include "hal/adc_types.h"
#include "driver/gpio.h"
#include "hal/gpio_types.h"


#define PIN_ANALOG_IN     4
#define DHT_PIN           13
#define LCD_SDA_GPIO      21
#define LCD_SCL_GPIO      22
#define LCD_I2C_NUM       I2C_NUM_0
#define LCD_I2C_ADDR      0x27  
#define UART_NUM          UART_NUM_0
#define UART_BAUD         115200
#define VREF              3.3f
#define ADC_MAX           4095

static adc_oneshot_unit_handle_t adc_handle = NULL;
static adc_channel_t channel;
static bool lcd_ok = false;

static void uart_init(void)
{
    const uart_config_t uart_config = {
        .baud_rate = UART_BAUD,
        .data_bits = UART_DATA_8_BITS,
        .parity    = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    uart_param_config(UART_NUM, &uart_config);
    uart_set_pin(UART_NUM, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
    uart_driver_install(UART_NUM, 256, 0, 0, NULL, 0);
}

static void adc_init(void){
    adc_unit_t unit_id;
    //Grab ADC channel from GPIO pin 
    esp_err_t r = adc_oneshot_io_to_channel(PIN_ANALOG_IN, &unit_id, &channel);
    if (r != ESP_OK) {
        char msg[] = "Error: GPIO 4 is not a valid ADC pin for this chip\n";
        uart_write_bytes(UART_NUM, msg, sizeof(msg) - 1);
        return;
    }

    //ADC Structure configuration requires a unit id, Clock source, and ULP mode
    adc_oneshot_unit_init_cfg_t init_cfg = {
        .unit_id = unit_id,
        .ulp_mode = ADC_ULP_MODE_DISABLE,
    };
    //Driver initializations
    r = adc_oneshot_new_unit(&init_cfg, &adc_handle);
    if (r != ESP_OK) {
        char msg[] = "Error: Failed to init ADC\n";
        uart_write_bytes(UART_NUM, msg, sizeof(msg) - 1);
        return;
    }

    //ADC channel configurations
    adc_oneshot_chan_cfg_t chan_cfg = {
        .atten = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };

    adc_oneshot_config_channel(adc_handle, channel, &chan_cfg);

}

static int read_adc(adc_channel_t channel)
{
    int raw = 0;
    esp_err_t r = adc_oneshot_read(adc_handle, channel, &raw);
    return (r == ESP_OK) ? raw : 0;
}
static void dht_gpio_init(void){
    gpio_config_t io_conf = {
        .pin_bit_mask = (1ULL << DHT_PIN),
        .mode = GPIO_MODE_INPUT_OUTPUT_OD,
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    
    gpio_config(&io_conf);
}

void dht_start()
{
    gpio_set_direction(DHT_PIN,GPIO_MODE_OUTPUT);
    gpio_set_level(DHT_PIN,0);
    vTaskDelay(pdMS_TO_TICKS(20));
    gpio_set_level(DHT_PIN, 1);
    esp_rom_delay_us(30);
    gpio_set_direction(DHT_PIN,GPIO_MODE_INPUT);
}

int wait_level(int level)
{
    int timeout = 0;

    while (gpio_get_level(DHT_PIN) == level)
    {
        if (++timeout > 200)
            return -1;

        esp_rom_delay_us(1);
    }

    return 0;
}
int dht_wait_response()
{
    if(wait_level(1) < 0) return -1;
    if(wait_level(0) < 0) return -1;
    if(wait_level(1) < 0) return -1;
    return 0;
}

int dht_read_bit()
{
    while(gpio_get_level(DHT_PIN) == 0);
    int count =0;
    while(gpio_get_level(DHT_PIN) == 1)
    {
        count++;
        esp_rom_delay_us(1);
    }
    if(count > 40)
        return 1;
    else 
        return 0;
}
void dht_read(uint8_t data[5])
{
    for(int i =0; i < 5; i++)
    {
        data[i] = 0;
        for(int j =0; j < 8; j++)
        {
            data[i] <<= 1;
            data[i] |= dht_read_bit();
        }
    }
}
//LCD set up
static esp_err_t lcd_i2c_init(void)
{
    i2c_config_t conf = {
        .mode = I2C_MODE_MASTER,
        .sda_io_num = LCD_SDA_GPIO,
        .scl_io_num = LCD_SCL_GPIO,
        .sda_pullup_en = GPIO_PULLUP_ENABLE,
        .scl_pullup_en = GPIO_PULLUP_ENABLE,
        .master.clk_speed = 100000,
    };
    esp_err_t err = i2c_param_config(LCD_I2C_NUM, &conf);
    if (err != ESP_OK) return err;
    return i2c_driver_install(LCD_I2C_NUM, conf.mode, 0, 0, 0);
}

static void lcd_send_cmd(uint8_t cmd)
{
    uint8_t data_u = cmd & 0xF0;
    uint8_t data_l = (cmd << 4) & 0xF0;
    uint8_t data_t[4] = {
        data_u | 0x0C,  
        data_u | 0x08,  
        data_l | 0x0C,  
        data_l | 0x08,  
    };
    i2c_master_write_to_device(LCD_I2C_NUM, LCD_I2C_ADDR, data_t, 4, pdMS_TO_TICKS(1000));
}

static void lcd_send_data(uint8_t data)
{
    uint8_t data_u = data & 0xF0;
    uint8_t data_l = (data << 4) & 0xF0;
    uint8_t data_t[4] = {
        data_u | 0x0D,  
        data_u | 0x09,  
        data_l | 0x0D,  
        data_l | 0x09,  
    };
    i2c_master_write_to_device(LCD_I2C_NUM, LCD_I2C_ADDR, data_t, 4, pdMS_TO_TICKS(1000));
}

static void lcd_init(void)
{
    usleep(50000);
    lcd_send_cmd(0x30);
    usleep(4500);
    lcd_send_cmd(0x30);
    usleep(200);
    lcd_send_cmd(0x30);
    usleep(200);
    lcd_send_cmd(0x20);  
    usleep(200);

    lcd_send_cmd(0x28);  
    usleep(1000);
    lcd_send_cmd(0x08); 
    usleep(1000);
    lcd_send_cmd(0x01);  
    usleep(2000);
    lcd_send_cmd(0x06); 
    usleep(1000);
    lcd_send_cmd(0x0C);  
    usleep(2000);
}

static void lcd_clear(void)
{
    lcd_send_cmd(0x01);
    usleep(5000);
}

static void lcd_set_cursor(int row, int col)
{
    uint8_t addr = (row == 0) ? 0x80 : 0xC0;
    lcd_send_cmd(addr | (col & 0x0F));
}

static void lcd_print(const char *str)
{
    while (*str) lcd_send_data((uint8_t)*str++);
}

void app_main(void)
{
    uart_init();
    adc_init();
    dht_gpio_init();

    if (lcd_i2c_init() == ESP_OK) {
        lcd_init();
        lcd_clear();
        lcd_ok = true;
    }

    while (1) {
        // thermistor ADC
        int adc_value = read_adc(channel);
        float voltage = (float)adc_value / (float)ADC_MAX * VREF;
        float rt = 10.0f * voltage / (VREF - voltage);
        float temp_k = 1.0f / (1.0f / (273.15f + 25.0f) + logf(rt / 10.0f) / 3950.0f);
        float temp_f = temp_k * 9.0f / 5.0f - 459.67f;  /* Kelvin to Fahrenheit */
        
        //DHT11 temperature humidity
        uint8_t data[5] = {0};
        int humidity = -1;
        int dht_temp = -1;
        dht_start();
        if(dht_wait_response() == 0){
            dht_read(data);
            if(data[4] == (data[0] + data[1] + data[2] + data[3])){
                humidity = data[0];
                dht_temp = (int)((float)data[2] * 9.0f / 5.0f + 32.0f);
            }
        }

        //for monitor
        char buf[256];
        int len = snprintf(buf, sizeof(buf),
            "ADC value: %d | Thermistor Temp: %.2fF | DHT Temp: %dF | Humidity: %d%%\n",
            adc_value,
            (double)temp_f,
            dht_temp,
            humidity
        );
        uart_write_bytes(UART_NUM, buf, len);

        //LCD display
        if (lcd_ok) {
            char lcd_row1[32];
            char lcd_row2[32];
            if (dht_temp >= 0) {
                snprintf(lcd_row1, sizeof(lcd_row1), "T1:%.1f T2:%d F", (double)temp_f, dht_temp);
            } else {
                snprintf(lcd_row1, sizeof(lcd_row1), "T1:%.1f T2:-- F", (double)temp_f);
            }
            if (humidity >= 0) {
                snprintf(lcd_row2, sizeof(lcd_row2), "Humidity: %d%%", humidity);
            } else {
                snprintf(lcd_row2, sizeof(lcd_row2), "Humidity: --%%");
            }
            lcd_set_cursor(0, 0);
            lcd_print(lcd_row1);
            lcd_set_cursor(1, 0);
            lcd_print(lcd_row2);
        }

        vTaskDelay(pdMS_TO_TICKS(2000));

    }

}
