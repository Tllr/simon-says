
#include "timerISR.h"
#include "helper.h"
#include "periph.h"
#include "LCD.h"
#include "serialATmega.h"
#include <stdlib.h>
#include <time.h>
#include <Stream.h>
#include <EEPROM.h>
// random move is rand() % 4 + 1

int get_joystick_direction()
{

    if (ADC_read(1) < 100 && ADC_read(0) > 500 && ADC_read(0) < 600)
    {
        return 4;
    }
    if (ADC_read(1) > 950 && ADC_read(0) > 500 && ADC_read(0) < 600)
    {
        return 2;
    }
    if (ADC_read(0) > 950 && ADC_read(1) > 500 && ADC_read(1) < 600)
    {
        return 1;
    }
    if (ADC_read(0) < 100 && ADC_read(1) > 500 && ADC_read(1) < 600)
    {
        return 3;
    }
    return 0;
}

void lcd_create_custom_character(uint8_t location, uint8_t charmap[8])
{

    location &= 0x07;
    lcd_send_command(0x40 | (location << 3));

    for (unsigned int i = 0; i < 8; i++)
    {
        lcd_write_character(charmap[i]);
    }
}

void lcd_display_custom_character(uint8_t location)
{
    location &= 0x07;
    lcd_write_character(location);
}

uint8_t diamond[8] = {
    0b00000,
    0b00100,
    0b01110,
    0b11111,
    0b01110,
    0b00100,
    0b00000,
    0b00000};

uint8_t star[8] = {
    0b00100,
    0b01110,
    0b11111,
    0b01110,
    0b11011,
    0b00000,
    0b00000,
    0b00000};

int dummy = 0;

int direction = 0;
int joystick_direction = 0;
int prev_joystick_dir = 0;

char pattern[128];
char input[128];
int inputPos = 0;

int score = 0;
int prevScore = 0;
int totalGames = 0;
int totalScore = 0;

int gameSpeed = 0;
int cursorPosition = 0;
int prevCursorPos = 0;

bool gameON = false;
bool gameOver = false;
bool gameRunning = false;
bool displayingPattern = false;
bool displayingStats = false;
bool gameReset = false;
bool hs = false;

void reset()
{
    inputPos = 0;
    score = 0;
    prevScore = 0;
    direction = 0;
    joystick_direction = 0;
    prev_joystick_dir = 0;

    gameSpeed = 0;
    cursorPosition = 0;
    prevCursorPos = 0;

    gameON = false;
    gameOver = false;
    gameRunning = false;
    displayingPattern = false;
    displayingStats = false;
    gameReset = false;
}

void startScreen()
{
    lcd_clear();
    lcd_goto_xy(0, 0);
    lcd_write_str("Start");
    if (!cursorPosition)
    {
        lcd_display_custom_character(0);
    }
    lcd_goto_xy(1, 0);
    lcd_write_str("Stats");
    if (cursorPosition)
    {
        lcd_display_custom_character(0);
    }
    if (!cursorPosition)
    {
        lcd_goto_xy(0, 6);
    }
}

void gameOverScreen()
{
    static char outScore[4];
    lcd_clear();
    lcd_goto_xy(0, 0);
    lcd_display_custom_character(2);
    sprintf(outScore, "%d", score);
    lcd_write_character(' ');
    lcd_write_str(outScore);
    lcd_write_character(' ');
    lcd_display_custom_character(2);
}

void resetScreen()
{
    lcd_clear();
    lcd_goto_xy(0, 0);
    lcd_write_str("Reset?");
    if (!cursorPosition)
    {
        lcd_display_custom_character(0);
    }
    lcd_goto_xy(1, 0);
    lcd_write_str("Continue?");
    if (cursorPosition)
    {
        lcd_display_custom_character(0);
    }
    if (!cursorPosition)
    {
        lcd_goto_xy(0, 7);
    }
}
void statsScreen()
{
    char highScore[4];
    char avg[4];
    lcd_clear();
    lcd_goto_xy(0, 0);
    lcd_write_str("High Score:");
    sprintf(highScore, "%d", EEPROM.read(0));
    lcd_write_str(highScore);
    lcd_goto_xy(1, 0);
    lcd_write_str("Avg:");
    EEPROM.get(1, totalGames);
    EEPROM.get(3, totalScore);
    sprintf(avg, "%d", totalScore / totalGames);
    lcd_write_str(avg);
}

void gameScreen()
{
    char outScore[4];
    char theHS[4];
    lcd_clear();
    sprintf(outScore, "%d", score);
    lcd_write_str("Score: ");
    lcd_write_str(outScore);
    lcd_goto_xy(1, 9);
    lcd_write_str("HS: ");
    int outputScore = EEPROM.read(0);
    sprintf(theHS, "%d", outputScore);
    lcd_write_str(theHS);
}

#define NUM_TASKS 6
// abcdefgh
int directions[5] = {0b00000000, 0b00000010, 0b00110000, 0b010000001, 0b00001100};
// neutral, up, right, down, left

void showDir(int dir)

{
    PORTB = SetBit(PORTB, 5, 0);

    for (int j = 0; j < 8; j++)
    {
        {
            PORTB = SetBit(PORTB, 4, ((directions[dir] >> (7 - j)) & 0x01));
            PORTB = SetBit(PORTB, 2, 1);
            PORTB = SetBit(PORTB, 2, 0);
        }
        PORTB = SetBit(PORTB, 5, 1);
    }
}

typedef struct _task
{
    signed char state;         // Task's current state
    unsigned long period;      // Task period
    unsigned long elapsedTime; // Time elapsed since last task tick
    int (*TickFct)(int);       // Task tick function
} task;

task tasks[NUM_TASKS];

enum buzzer
{
    buzzer_start,
    buzzer_running,
    buzzer_special
} buzzer_state;
void setup_pwm(uint16_t frequency)
{

    TCCR1A |= (1 << WGM11);                // set WGM11 = 1
    TCCR1A &= ~(1 << WGM10);               // set WGM10 = 0
    TCCR1B |= (1 << WGM13) | (1 << WGM12); // set WGM 13 and 12 = 1
    // WGM13:10 = 1110
    // change specific bits in the TCCR1A timer in order to make the mode FAST PWM with ICR1 as top
    // if WGM13:WGM10 = 14, this mode is achieved

    // Set non-inverting mode for OC1A (Pin 9)
    TCCR1A |= (1 << COM1A1);  // set COM1A1 to 1
    TCCR1A &= ~(1 << COM1A0); // set COM1A0 = 0

    // Set Prescaler to 8
    TCCR1B |= (1 << CS11);
    TCCR1B &= ~((1 << CS12) | (1 << CS10));
    // CS12:10 determine the prescaler of timer1, so make sure their prescaler is 8
    uint16_t top = (F_CPU / (frequency * 8)) - 1;
    // calculate top
    ICR1 = top; // Set TOP value

    // Set initial duty cycle to 50% (OCR1A = TOP / 2)
    OCR1A = top / 2;
}
int buzzer_tick(int state)
{
    static int musicTimer = 0;
    static uint16_t musicTimerInverse = 0;
    switch (buzzer_state)
    {
    case buzzer_start:
        buzzer_state = buzzer_running;
        break;
    case buzzer_running:
        if (!gameOver)
        {
            buzzer_state = buzzer_running;
        }
        else
        {
            buzzer_state = buzzer_special;
            musicTimer = 0;
            musicTimerInverse = 0;
        }
        break;
    case buzzer_special:
        if (gameOver)
        {
            buzzer_state = buzzer_special;
        }
        else
        {
            buzzer_state = buzzer_running;
        }
        break;

    default:
        break;
    }
    switch (buzzer_state)
    {
    case buzzer_start:
        break;
    case buzzer_running:
        switch (direction)
        {
        case 0:
            TCCR1B &= ~((1 << CS12) | (1 << CS11) | (1 << CS10)); // set the prescaler bits to 0
            break;
        case 1:
            setup_pwm(1500);
            break;
        case 2:
            setup_pwm(2000);
            break;
        case 3:
            setup_pwm(500);
            break;
        case 4:
            setup_pwm(1000);
            break;
        default:
            break;
        }
        break;
    case buzzer_special:
        if (hs)
        {
            setup_pwm(musicTimer);
            if (musicTimer < 1500)
            {
                musicTimer++;
            }
            else
            {
                setup_pwm(1500 - musicTimerInverse);
                musicTimerInverse++;
            }
        }
        else
        {
            if (musicTimer < 500)
            {
                TCCR1B &= ~((1 << CS12) | (1 << CS11) | (1 << CS10)); // set the prescaler bits to 0
            }
            else if (musicTimer >= 500 && musicTimer < 1500)
            {
                setup_pwm(1000);
            }
            else if (musicTimer >= 1500 && musicTimer < 2500)
            {
                setup_pwm(500);
            }
            else
            {
                setup_pwm(250);
            }
            musicTimer++;
        }

        break;

    default:
        break;
    }
}

enum joystick
{
    joy_start,
    joy_read
} joy_state;

enum LCD
{
    LCD_start,
    LCD_OFF,
    LCD_ON,
    LCD_stats,
    LCD_running,
    LCD_reset,
    LCD_waiting,
    LCD_gameOver
} LCD_state;

int joy_tick(int state)
{
    switch (joy_state)
    {
    case joy_start:
        joy_state = joy_read;
        break;
    case joy_read:
        joystick_direction = get_joystick_direction();

        if (gameRunning && !displayingPattern && !gameReset)
        {
            direction = joystick_direction;
            if (joystick_direction != prev_joystick_dir && get_joystick_direction() == 0 && prev_joystick_dir != 0)
            {
                input[inputPos] = prev_joystick_dir;
                if (pattern[inputPos] != input[inputPos])
                {
                    gameOver = true;
                }
                inputPos++;
                prev_joystick_dir = joystick_direction;
            }
            if (joystick_direction != prev_joystick_dir)
            {
                prev_joystick_dir = joystick_direction;
            }
        }
        else if (gameON && !gameRunning && LCD_state == LCD_ON)
        {
            if (joystick_direction != prev_joystick_dir && joystick_direction == 0 && prev_joystick_dir == 3)
            {
                prev_joystick_dir = joystick_direction;
                if (!cursorPosition)
                {
                    cursorPosition = 1;
                }
            }
            else if (joystick_direction != prev_joystick_dir && joystick_direction == 0 && prev_joystick_dir == 1)
            {
                prev_joystick_dir = joystick_direction;
                if (cursorPosition)
                {
                    cursorPosition = 0;
                }
            }
            if (joystick_direction != prev_joystick_dir)
            {
                prev_joystick_dir = joystick_direction;
            }
        }
        if (gameON && gameReset && LCD_state == LCD_reset)
        {
            if (joystick_direction != prev_joystick_dir && joystick_direction == 0 && prev_joystick_dir == 3)
            {
                prev_joystick_dir = joystick_direction;
                if (!cursorPosition)
                {
                    cursorPosition = 1;
                }
            }
            else if (joystick_direction != prev_joystick_dir && joystick_direction == 0 && prev_joystick_dir == 1)
            {
                prev_joystick_dir = joystick_direction;
                if (cursorPosition)
                {
                    cursorPosition = 0;
                }
            }
            if (joystick_direction != prev_joystick_dir)
            {
                prev_joystick_dir = joystick_direction;
            }
        }

        break;

    default:
        break;
    }
}

int LCD_tick(int state)
{
    static int gameOverTimer = 0;
    static int subTimer = 0;
    switch (LCD_state)
    {
    case LCD_start:
        LCD_state = LCD_OFF;
        break;
    case LCD_OFF:
        if (!gameON)
        {
            LCD_state = LCD_OFF;
        }
        else
        {
            LCD_state = LCD_ON;
            startScreen();
        }
        break;
    case LCD_ON:
        if (gameON && !gameRunning && !displayingStats)
        {
            LCD_state = LCD_ON;
            if (cursorPosition != prevCursorPos)
            {
                startScreen();
                prevCursorPos = cursorPosition;
            }
        }
        else if (gameON && gameRunning)
        {
            LCD_state = LCD_waiting;
            displayingPattern = true;
            EEPROM.get(1, totalGames);
            EEPROM.put(1, totalGames + 1);
            tasks[4].period = 1000;
            tasks[4].elapsedTime = 1000;
            lcd_clear();
            lcd_write_str("Showing Pattern..");
        }
        else if (gameON && displayingStats)
        {
            LCD_state = LCD_stats;
            lcd_clear();
            statsScreen();
        }
        else
        {
            LCD_state = LCD_OFF;
            lcd_clear();
        }
        break;
    case LCD_stats:
        if (displayingStats)
        {
            LCD_state = LCD_stats;
        }
        else
        {
            LCD_state = LCD_ON;
            startScreen();
        }
        break;
    case LCD_running:
        if (gameReset)
        {
            LCD_state = LCD_reset;
            gameRunning = false;
            lcd_clear();
            resetScreen();
        }
        else if (gameOver)
        {
            LCD_state = LCD_gameOver;
            gameRunning = false;
            inputPos = 0;
            if (score > EEPROM.read(0))
            {
                hs = true;
            }
            lcd_clear();
            gameOverScreen();
        }
        else if (inputPos > score)
        {
            score++;

            displayingPattern = true;
            LCD_state = LCD_waiting;
            if (tasks[4].period >= 50)
            {
                tasks[4].period = int(tasks[4].period * 0.9);
                tasks[4].elapsedTime = tasks[4].period;
            }
            else
            {
                tasks[4].period = 50;
                tasks[4].elapsedTime = 50;
            }
            lcd_clear();
            lcd_write_str("Showing Pattern");
            inputPos = 0;
        }

        break;
    case LCD_reset:
        if (gameReset)
        {
            LCD_state = LCD_reset;
            if (cursorPosition != prevCursorPos)
            {
                resetScreen();
                prevCursorPos = cursorPosition;
            }
        }
        else if (!gameReset && !gameRunning)
        {
            LCD_state = LCD_gameOver;
            gameRunning = false;
            gameOver = false;
            inputPos = 0;
            EEPROM.get(1, totalGames);
            EEPROM.put(1, totalGames - 1);
            EEPROM.get(3, totalScore);
            EEPROM.put(3, totalScore - score); // game over state adds back score so this cancels out
            lcd_clear();
            gameOverScreen();
        }
        else if (!gameReset && gameRunning)
        {
            LCD_state = LCD_running;
            inputPos = 0;
            gameScreen();
        }
        break;
    case LCD_waiting:
        if (displayingPattern)
        {
            LCD_state = LCD_waiting;
        }
        else
        {
            LCD_state = LCD_running;
            lcd_clear();
            gameScreen();
        }
        break;
    case LCD_gameOver:
        if (gameOverTimer % 500 == 0)
        {
            subTimer++;
        }
        if (subTimer % 2 == 0 && gameOverTimer % 500 == 0)
        {
            gameOverScreen();
        }
        else if (subTimer % 2 != 0 && gameOverTimer % 500 == 0)
        {
            lcd_clear();
        }
        if (gameOverTimer > 3000)
        {
            gameOverTimer = 0;
            gameOver = false;
            subTimer = 0;
            LCD_state = LCD_ON;
            if (score > EEPROM.read(0))
            {
                EEPROM.write(0, score);
                hs = false;
            }
            EEPROM.get(3, totalScore);
            if (65536 - totalScore < score)
            {
                totalScore = 0;
                totalGames = 0;
                EEPROM.put(1, totalGames);
            } // prevent overflow
            EEPROM.put(3, totalScore + score);

            score = 0;
            startScreen();
        }
        gameOverTimer++;
        break;

    default:
        break;
    }
}
enum display_pattern
{
    display_start,
    display_wait,
    display_display
} display_state;

int display_tick(int state)
{
    static int timer = 0;
    switch (display_state)
    {
    case display_start:
        display_state = display_wait;
        break;
    case display_wait:
        if (!displayingPattern)
        {
            display_state = display_wait;
        }

        else
        {
            display_state = display_display;
            pattern[score] = (rand() % 4) + 1;
            timer = 0;
        }
        break;
    case display_display:
        if (timer / 2 <= score)
        {
            display_state = display_display;
        }
        else
        {
            display_state = display_wait;
            displayingPattern = false;
        }
        if (timer / 2 <= score)
        {
            if (timer % 2 == 0)
            {
                direction = pattern[timer / 2];
                timer++;
            }
            else
            {
                direction = 0;
                timer++;
            }
        }
        break;

    default:
        break;
    }
}

void navigate()
{
    if (LCD_state == LCD_ON && cursorPosition == 0)
    {
        gameRunning = true;
    }
    if (LCD_state == LCD_ON && cursorPosition == 1)
    {
        displayingStats = true;
    }
    if (LCD_state == LCD_reset && cursorPosition == 0)
    {
        gameReset = false;
    }
    if (LCD_state == LCD_reset && cursorPosition == 1)
    {
        gameRunning = true;
        gameReset = false;
    }
    if (LCD_state == LCD_stats)
    {
        displayingStats = false;
    }
}

enum button
{
    button_start,
    button_pressed,
    button_unpressed,
    joystick_pressed
} button_state;

int button_tick(int state)
{
    switch (button_state)
    {
    case button_start:
        button_state = button_unpressed;
        break;
    case button_unpressed:
        if (GetBit(PINC, 3))
        {
            button_state = button_pressed;
            if (gameON && LCD_state == LCD_ON)
            {
                reset();
            }
            else
            {
                gameON = true;
            }
            if (gameRunning && LCD_state == LCD_running)
            {
                gameReset = true;
            }
        }
        if (!GetBit(PINC, 2))
        {
            button_state = joystick_pressed;
        }
        break;
    case button_pressed:
        if (!GetBit(PINC, 3))
        {
            button_state = button_unpressed;
        }
        break;
    case joystick_pressed:
        if (GetBit(PINC, 2))
        {
            navigate();
            button_state = button_unpressed;
        }
        break;

    default:
        break;
    }
}
enum shireg
{
    shireg_start,
    shireg_transmit
} shireg_state;

int shireg_tick(int state)
{
    switch (shireg_state)
    {
    case shireg_start:
        shireg_state = shireg_transmit;
        break;
    case shireg_transmit:
        shireg_state = shireg_transmit;
        break;
    default:
        break;
    }
    switch (shireg_state)
    {
    case shireg_start:
        break;
    case shireg_transmit:
        switch (direction)
        {
        case 0:
            showDir(0);
            break;
        case 1:
            showDir(1);
            break;
        case 2:
            showDir(2);
            break;
        case 3:
            showDir(3);
            break;
        case 4:
            showDir(4);
            break;
        default:
            break;
        }

        break;
    default:
        break;
    }
}

const unsigned long GCD_PERIOD = 1;

void TimerISR()
{
    for (unsigned int i = 0; i < NUM_TASKS; i++)
    { // Iterate through each task in the task array
        if (tasks[i].elapsedTime == tasks[i].period)
        {                                                      // Check if the task is ready to tick
            tasks[i].state = tasks[i].TickFct(tasks[i].state); // Tick and set the next state for this task
            tasks[i].elapsedTime = 0;                          // Reset the elapsed time for the next tick
        }
        tasks[i].elapsedTime += GCD_PERIOD; // Increment the elapsed time by GCD_PERIOD
    }
}

int main(void)
{
    DDRB = 0xFF;
    PORTB = 0x00;

    DDRD = 0xFF;
    PORTD = 0x00;

    DDRC = 0x00;
    PORTC = 0xFF;
    serial_init(9600);
    ADC_init(); // initializes ADC

    if (EEPROM.read(0) == 255)
    {
        EEPROM.write(0, 0);
    }
    if (EEPROM.read(1) == 255)
    {
        EEPROM.write(1, 0);
    }
    if (EEPROM.read(2) == 255)
    {
        EEPROM.write(2, 0);
    }
    if (EEPROM.read(3) == 255)
    {
        EEPROM.write(3, 0);
    }
    if (EEPROM.read(4) == 255)
    {
        EEPROM.write(4, 0);
    }
    TCCR1A |= (1 << WGM11); // Fast PWM, WGM bits
    TCCR1B |= (1 << WGM13) | (1 << WGM12);
    TCCR1A |= (1 << COM1A1); // Non-inverting mode

    ICR1 = 1023; // Set TOP value for PWM
    OCR1A = 512; // Set initial duty cycle to 50%

    // TODO: Initialize tasks here
    //  e.g. tasks[0].period = TASK1_PERIOD
    //  tasks[0].state = ...
    //  tasks[0].elapsedTime = ...
    //  tasks[0].TickFct = &task1_tick_function;
    tasks[0].period = 1;
    tasks[0].state = shireg_start;
    tasks[0].elapsedTime = 1;
    tasks[0].TickFct = shireg_tick;
    tasks[1].period = 200;
    tasks[1].state = button_start;
    tasks[1].elapsedTime = 200;
    tasks[1].TickFct = button_tick;
    tasks[2].period = 1;
    tasks[2].state = LCD_start;
    tasks[2].elapsedTime = 1;
    tasks[2].TickFct = LCD_tick;
    tasks[3].period = 100;
    tasks[3].state = joy_start;
    tasks[3].elapsedTime = 100;
    tasks[3].TickFct = joy_tick;
    tasks[4].period = 1000 - (100 * gameSpeed);
    tasks[4].state = display_start;
    tasks[4].elapsedTime = 1000 - (100 * gameSpeed);
    tasks[4].TickFct = display_tick;
    tasks[5].period = 1;
    tasks[5].state = buzzer_start;
    tasks[5].elapsedTime = 1;
    tasks[5].TickFct = buzzer_tick;
    lcd_init();
    lcd_create_custom_character(0, diamond);
    lcd_create_custom_character(2, star);
    TimerSet(GCD_PERIOD);
    srand((unsigned int)(time(NULL)));
    TimerOn();

    while (1)
    {
    }

    return 0;
}

// Feel free to implement your tasks' tick functions under here