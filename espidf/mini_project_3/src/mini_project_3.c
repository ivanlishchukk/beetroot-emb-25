#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "driver/gpio.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define ENC_CLK_PIN GPIO_NUM_5 // CLK - вихід A модуля
#define ENC_DT_PIN GPIO_NUM_6  // DT - вихід B модуля
#define ENC_SW_PIN GPIO_NUM_7  // SW - кнопка: натиснута = 0

#define POLL_MS 10          // як часто читаємо ніжки, мс (1 тік FreeRTOS при 100 Гц)
#define BUTTON_STABLE_MS 50 // скільки новий рівень кнопки має триматися, щоб йому повірити

// Стан енкодера одним числом: (CLK << 1) | DT, тобто від 0 до 3.
#define ENC_REST 3 // стан спокою між позиціями: CLK = 1, DT = 1

// Крок між двома сусідніми станами: ENC_STEP_TABLE[звідки][куди].
// Поворот вправо проходить 3 -> 1 -> 0 -> 2 -> 3, вліво 3 -> 2 -> 0 -> 1 -> 3.
// +1 - крок вправо, -1 - крок вліво, 0 - стан не змінився або проміжний стан проскочив.
static const int8_t ENC_STEP_TABLE[4][4] = {
    // куди: 0   1   2   3
    {0, -1, +1, 0}, // звідки 0 (0, 0)
    {+1, 0, 0, -1}, // звідки 1 (0, 1)
    {-1, 0, 0, +1}, // звідки 2 (1, 0)
    {0, +1, -1, 0}, // звідки 3 (1, 1)
};

static void input_pin_init(gpio_num_t pin)
{
    ESP_ERROR_CHECK(gpio_reset_pin(pin));
    ESP_ERROR_CHECK(gpio_set_direction(pin, GPIO_MODE_INPUT));
}

static int read_encoder_state(void)
{
    return (gpio_get_level(ENC_CLK_PIN) << 1) | gpio_get_level(ENC_DT_PIN);
}

// Викликати на кожному проході з поточним станом енкодера (0..3).
// Повертає +1, коли завершився поворот вправо на одну позицію, -1 - вліво, інакше 0.
// Рішення приймається, лише коли ручка повернулась у стан спокою: брязкіт і
// півповороту туди-назад дають суму кроків 0 або ±1 і відкидаються.
static int encoder_update(int state)
{
    static int prev_state = ENC_REST; // стан на попередньому проході
    static int steps = 0;             // сума кроків від останнього стану спокою

    if (state == prev_state)
    {
        return 0;
    }

    steps += ENC_STEP_TABLE[prev_state][state];
    prev_state = state;

    if (state != ENC_REST)
    {
        return 0; // поворот ще триває
    }

    int turn = 0;
    if (steps >= 2)
    {
        turn = +1;
    }
    else if (steps <= -2)
    {
        turn = -1;
    }
    steps = 0;
    return turn;
}

// Викликати на кожному проході з сирим рівнем кнопки (0 - натиснута).
// Повертає true один раз на натискання: коли рівень 0 протримався BUTTON_STABLE_MS.
static bool button_update(int raw_level)
{
    static int stable_level = 1; // рівень, якому вже повірили (1 - відпущена)
    static int changed_ms = 0;   // скільки мс сирий рівень відрізняється від stable_level

    if (raw_level == stable_level)
    {
        changed_ms = 0;
        return false;
    }

    changed_ms += POLL_MS;
    if (changed_ms < BUTTON_STABLE_MS)
    {
        return false;
    }

    stable_level = raw_level;
    changed_ms = 0;
    return stable_level == 0; // подія лише на натискання, не на відпускання
}

void app_main(void)
{
    input_pin_init(ENC_CLK_PIN);
    input_pin_init(ENC_DT_PIN);
    input_pin_init(ENC_SW_PIN);

    printf("Safe step 1: encoder events. Turn the knob or press it.\n");

    int position = 0; // лише для перевірки: +1 на кожен RIGHT, -1 на кожен LEFT

    while (1)
    {
        int turn = encoder_update(read_encoder_state());
        if (turn > 0)
        {
            position++;
            printf("RIGHT  position = %d\n", position);
        }
        else if (turn < 0)
        {
            position--;
            printf("LEFT   position = %d\n", position);
        }

        if (button_update(gpio_get_level(ENC_SW_PIN)))
        {
            printf("BUTTON\n");
        }

        vTaskDelay(pdMS_TO_TICKS(POLL_MS));
    }
}