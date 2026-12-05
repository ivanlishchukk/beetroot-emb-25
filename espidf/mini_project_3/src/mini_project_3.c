#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <unistd.h>

#include "driver/gpio.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define ENC_CLK_PIN GPIO_NUM_5 // CLK - вихід A модуля
#define ENC_DT_PIN GPIO_NUM_6  // DT - вихід B модуля
#define ENC_SW_PIN GPIO_NUM_7  // SW - кнопка: натиснута = 0

#define POLL_MS 10          // як часто читаємо ніжки, мс (1 тік FreeRTOS при 100 Гц)
#define BUTTON_STABLE_MS 50 // скільки новий рівень кнопки має триматися, щоб йому повірити

#define CODE_LEN 4     // цифр у коді
#define MAX_ATTEMPTS 3 // спроб до блокування

static const int SECRET_CODE[CODE_LEN] = {1, 2, 4, 5};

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

typedef enum
{
    SAFE_ENTERING, // чекаємо або набираємо код
    SAFE_OPEN,     // код правильний, сейф відкрито
    SAFE_LOCKED,   // спроби вичерпано - чекаємо перезавантаження плати
} safe_state_t;

static safe_state_t safe_state = SAFE_ENTERING;
static int entered[CODE_LEN];  // підтверджені цифри
static int entered_count = 0;  // скільки цифр уже підтверджено
static int current_digit = 0;  // цифра, яку зараз крутимо
static int current_dir = 0;    // бік поточної цифри: +1 вправо, -1 вліво, 0 - цифру ще не почато
static int attempts_used = 0;  // використані спроби: неправильний код або RESET
static bool line_open = false; // у моніторі недописаний рядок "Code: ..."

// Рядок без \n лежить у буфері stdout. fflush віддає його драйверу консолі,
// fsync просить драйвер одразу відправити байти: USB-консоль ESP32-S3 сама відправляє лише на \n.
static void flush_console(void)
{
    fflush(stdout);
    fsync(fileno(stdout));
}

static void end_line_if_open(void)
{
    if (line_open)
    {
        printf("\n");
        line_open = false;
    }
}

static void reset_entry(void)
{
    entered_count = 0;
    current_digit = 0;
    current_dir = 0;
}

static void use_attempt(const char *reason)
{
    attempts_used++;
    end_line_if_open();
    if (attempts_used >= MAX_ATTEMPTS)
    {
        safe_state = SAFE_LOCKED;
        printf("%s - attempts left 0. LOCKED until board restart\n", reason);
    }
    else
    {
        printf("%s - attempts left %d\n", reason, MAX_ATTEMPTS - attempts_used);
    }
}

static void check_code(void)
{
    bool match = true;
    for (int i = 0; i < CODE_LEN; i++)
    {
        if (entered[i] != SECRET_CODE[i])
        {
            match = false;
        }
    }
    reset_entry();

    if (match)
    {
        attempts_used = 0;
        safe_state = SAFE_OPEN;
        end_line_if_open();
        printf("OPEN - press the knob to close\n");
    }
    else
    {
        use_attempt("WRONG CODE");
    }
}

static void safe_on_turn(int turn)
{
    if (safe_state != SAFE_ENTERING)
    {
        return; // відкрито або заблоковано - поворот нічого не змінює
    }

    if (current_dir == 0)
    {
        // Перша цифра: перший поворот у будь-який бік ставить 0.
        current_dir = turn;
        current_digit = 0;
        printf("Code: 0");
        line_open = true;
    }
    else if (turn == current_dir)
    {
        // Той самий бік: +1, після 9 - знову 0. \b повертає курсор на місце цифри.
        current_digit = (current_digit + 1) % 10;
        printf("\b%d", current_digit);
    }
    else
    {
        // Протилежний бік: цифру підтверджено.
        entered[entered_count] = current_digit;
        entered_count++;
        if (entered_count == CODE_LEN)
        {
            check_code();
            return;
        }
        current_dir = turn; // наступна цифра починається з 0
        current_digit = 0;
        printf(" 0");
    }
    flush_console();
}

static void safe_on_button(void)
{
    if (safe_state == SAFE_LOCKED)
    {
        return; // заблоковано - кнопка нічого не робить
    }
    if (safe_state == SAFE_OPEN)
    {
        safe_state = SAFE_ENTERING;
        reset_entry();
        printf("CLOSED - enter the code\n");
        return;
    }
    reset_entry();
    use_attempt("RESET"); // за умовою RESET - теж спроба
}

void app_main(void)
{
    input_pin_init(ENC_CLK_PIN);
    input_pin_init(ENC_DT_PIN);
    input_pin_init(ENC_SW_PIN);

    printf("Safe step 2: turn the knob to enter the code. Attempts: %d\n", MAX_ATTEMPTS);

    while (1)
    {
        int turn = encoder_update(read_encoder_state());
        if (turn != 0)
        {
            safe_on_turn(turn);
        }

        if (button_update(gpio_get_level(ENC_SW_PIN)))
        {
            safe_on_button();
        }

        vTaskDelay(pdMS_TO_TICKS(POLL_MS));
    }
}