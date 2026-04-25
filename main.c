#include "soc/gpio_reg.h"
#include "soc/gpio_struct.h"
#include "driver/timer.h"
#include "esp_attr.h"
#include "driver/gpio.h"
#include "soc/rtc.h"
#include "soc/timer_group_reg.h"
#include "soc/timer_group_struct.h"
#include "esp_rom_sys.h"

#define INPUT_PIN GPIO_NUM_16
#define OUTPUT_PIN GPIO_NUM_12

volatile uint64_t previousEdgeTime = 0;
volatile uint64_t currentEdgeTime = 0;
volatile uint64_t pulseWidth = 0;
volatile bool newEdgeDetected = false;
volatile bool isNegativeEdge = false;

void IRAM_ATTR gpio_isr_handler(void* arg) {
    newEdgeDetected = true;
    isNegativeEdge = (gpio_get_level(INPUT_PIN) == 0);
}

void app_main(void) {
    // Your existing initialization code here
    
    // Disable watchdog timer
    REG_WRITE(TIMG_WDTFEED_REG(0), TIMG_WDT_FEED);
    REG_WRITE(TIMG_WDTFEED_REG(1), TIMG_WDT_FEED);

    // Set CPU frequency to 240 MHz for consistent timing
    rtc_cpu_freq_config_t config;
    rtc_clk_cpu_freq_get_config(&config);
    rtc_clk_cpu_freq_set_config(&config);

    // Configure GPIO for input pin
    gpio_config_t io_conf;
    io_conf.intr_type = GPIO_INTR_POSEDGE;
    io_conf.pin_bit_mask = (1ULL << INPUT_PIN);
    io_conf.mode = GPIO_MODE_INPUT;
	io_conf.pull_up_en = GPIO_PULLUP_ENABLE;
    io_conf.pull_down_en = GPIO_PULLDOWN_DISABLE;
    gpio_config(&io_conf);

    // Configure GPIO for output pin
    io_conf.intr_type = GPIO_INTR_DISABLE;
    io_conf.pin_bit_mask = (1ULL << OUTPUT_PIN);
    io_conf.mode = GPIO_MODE_OUTPUT;
    io_conf.pull_up_en = GPIO_PULLUP_DISABLE;
    io_conf.pull_down_en = GPIO_PULLDOWN_ENABLE;
    gpio_config(&io_conf);

    // Configure timer for high resolution timestamp
    timer_config_t timer_config = {
        .alarm_en = TIMER_ALARM_DIS,
        .counter_en = TIMER_START,
        .intr_type = TIMER_INTR_LEVEL,
        .counter_dir = TIMER_COUNT_UP,
        .auto_reload = TIMER_AUTORELOAD_DIS,
	    .divider = 2   // 1 us per tick
    };
    timer_init(TIMER_GROUP_0, TIMER_0, &timer_config);
    timer_set_counter_value(TIMER_GROUP_0, TIMER_0, 0);

    // Install GPIO ISR service
    gpio_install_isr_service(0);
    gpio_isr_handler_add(INPUT_PIN, gpio_isr_handler, (void*) INPUT_PIN);

    while (1) {
        if (newEdgeDetected && isNegativeEdge) {
            currentEdgeTime = timer_group_get_counter_value_in_isr(TIMER_GROUP_0, TIMER_0);
            
            int lowCount = 0;
            for (int i = 0; i < 10; i++) {
                esp_rom_delay_us(100);
                if (gpio_get_level(INPUT_PIN) == 0) {
                    lowCount++;
                } else {
                    lowCount = 0;
                    i = -1; // Restart the loop
           }
            }

            if (lowCount == 10) {
                pulseWidth = currentEdgeTime - previousEdgeTime;
                previousEdgeTime = currentEdgeTime;
                uint32_t delay_time_us = pulseWidth / 3;

                if (delay_time_us > 1000) {
                    uint64_t start_time = timer_group_get_counter_value_in_isr(TIMER_GROUP_0, TIMER_0);
                    while ((timer_group_get_counter_value_in_isr(TIMER_GROUP_0, TIMER_0) - start_time) < (delay_time_us - 1000)) {
                        asm volatile ("nop");
                    }
                }

                GPIO.out_w1tc = (1 << OUTPUT_PIN); // Set output low

                newEdgeDetected = false;
				
				GPIO.out_w1ts = (1 << OUTPUT_PIN); // Set output high
                while (1) {
                    if (newEdgeDetected && !isNegativeEdge) {
                        currentEdgeTime = timer_group_get_counter_value_in_isr(TIMER_GROUP_0, TIMER_0);
                        pulseWidth = currentEdgeTime - previousEdgeTime;
                        previousEdgeTime = currentEdgeTime;
                        delay_time_us = pulseWidth / 3;

                        uint64_t start_time = timer_group_get_counter_value_in_isr(TIMER_GROUP_0, TIMER_0);
                        while ((timer_group_get_counter_value_in_isr(TIMER_GROUP_0, TIMER_0) - start_time) < delay_time_us) {
                            asm volatile ("nop");
                        }

						GPIO.out_w1tc = (1 << OUTPUT_PIN); // Set output low
                        newEdgeDetected = false;
                        break;
                    }
  }
            }
}
}
}