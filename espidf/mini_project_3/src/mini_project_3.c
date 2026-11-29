#include <driver/gpio.h>
#include <esp_err.h>
#include <esp_task.h>

void app_main(void)
{

    ESP_ERROR_CHECK(gpio_reset_pin(GPIO_NUM_7)); // вхід SW
    ESP_ERROR_CHECK(gpio_set_direction(GPIO_NUM_7, GPIO_MODE_INPUT));

    ESP_ERROR_CHECK(gpio_reset_pin(GPIO_NUM_6)); // DT
    ESP_ERROR_CHECK(gpio_set_direction(GPIO_NUM_6, GPIO_MODE_INPUT));

    ESP_ERROR_CHECK(gpio_reset_pin(GPIO_NUM_5)); // CLK
    ESP_ERROR_CHECK(gpio_set_direction(GPIO_NUM_5, GPIO_MODE_INPUT));

    while (1)
    {
        printf("CLK, DT, SW \n");
        printf("%d, %d, %d \n", gpio_get_level(GPIO_NUM_5), gpio_get_level(GPIO_NUM_6), gpio_get_level(GPIO_NUM_7));
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}