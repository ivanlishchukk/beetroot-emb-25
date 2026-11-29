#include <driver/gpio.h>
#include <esp_err.h>
#include <esp_task.h>

int CLK_latest = 1;
int DT_latest = 1;
int SW_latest = 1;

int CLK_printed = 0;
int DT_printed = 0;
int SW_printed = 0;

void app_main(void)
{

    ESP_ERROR_CHECK(gpio_reset_pin(GPIO_NUM_5)); // CLK
    ESP_ERROR_CHECK(gpio_set_direction(GPIO_NUM_5, GPIO_MODE_INPUT));

    ESP_ERROR_CHECK(gpio_reset_pin(GPIO_NUM_6)); // DT
    ESP_ERROR_CHECK(gpio_set_direction(GPIO_NUM_6, GPIO_MODE_INPUT));

    ESP_ERROR_CHECK(gpio_reset_pin(GPIO_NUM_7)); // вхід SW
    ESP_ERROR_CHECK(gpio_set_direction(GPIO_NUM_7, GPIO_MODE_INPUT));

    while (1)
    {
        CLK_latest = gpio_get_level(GPIO_NUM_5);
        DT_latest = gpio_get_level(GPIO_NUM_6);
        SW_latest = gpio_get_level(GPIO_NUM_7);

        if (CLK_latest != CLK_printed || DT_latest != DT_printed ||
            SW_latest != SW_printed)
        {
            printf("CLK, DT, SW \n");
            printf("%d, %d, %d \n", CLK_latest, DT_latest, SW_latest);
        }

        CLK_printed = CLK_latest;
        DT_printed = DT_latest;
        SW_printed = SW_latest;

        vTaskDelay(pdMS_TO_TICKS(10));
    }
}