# Simon Says on Arduino

A handheld **Simon Says memory game** built on an Arduino Uno (ATmega328P). The game plays a random, ever-growing pattern on eight LEDs with a matching tone for each direction. You repeat it with an analog joystick, and one wrong move ends the game. Menus and scores appear on an LCD, and your **high score and lifetime average are saved in EEPROM**, so they survive power cycles.

The firmware is bare-metal-style C/C++ with direct register access (ADC, Timer1 PWM, GPIO). It is built as a set of **six cooperating state machines on a 1 ms scheduler**, with no `delay()` calls anywhere, so the display, sound, joystick and menus all stay responsive at once.

<!-- TODO: add a photo or GIF of the finished build -->
![Simon Says build](docs/images/Physicalbuild.jpg)

## Highlights

- **Random, growing pattern:** one new step is added every round, and the whole sequence is replayed each time (up to 128 steps).
- **Light and sound feedback:** each direction has its own LED combination and its own buzzer tone, during playback and as you move the joystick.
- **Progressive difficulty:** playback speeds up about 10% every round, down to a floor of about 50 ms per step.
- **8 LEDs from 3 pins:** a shift register drives a bank of red, green, blue and yellow LEDs.
- **LCD menu system:** Start / Stats menu, live score and high score during play, a pause menu (Reset / Continue), and custom LCD characters (diamond cursor, star icons).
- **Persistent stats:** high score, games played and total score are stored in EEPROM, with first-boot initialization and overflow protection.
- **Game-over effects:** blinking star-framed score screen, a descending tone sequence, or a rising and falling sweep for a new high score.

## Complexities implemented

| # | Feature | How it works |
|---|---|---|
| 1 | **Shift register** | Controls 8 LEDs using only 3 Arduino output pins (data, shift clock, latch), bit-banged in `showDir()` |
| 2 | **Custom LCD characters and non-volatile storage** | Diamond and star glyphs are written to the LCD's CGRAM, and the stats live in EEPROM |
| 3 | **Passive buzzer** | Timer1 Fast PWM generates a distinct tone per direction during playback and the game-over sounds |

## How to play

| Input | Action |
|---|---|
| ON/OFF button | Power the game on; from the main menu, power it off; during a game, open the pause menu |
| Joystick up / down | Move the menu cursor |
| Joystick push-button | Select the highlighted menu item |
| Joystick up / right / down / left | Repeat the pattern |

1. Press the ON/OFF button to wake the LCD, then choose **Start**.
2. Watch the LEDs and listen to the tones as the pattern plays ("Showing Pattern...").
3. Repeat it with the joystick. An input is registered when the stick **returns to center**, and only the four straight directions count (diagonals are ignored).
4. Finish the whole sequence to earn a point; the pattern grows and speeds up. One wrong move ends the game.

**Pausing:** pressing the ON/OFF button mid-game opens a *Reset / Continue* menu. **Continue** resumes the round, but the pattern is *not* replayed, so you have to remember it and start your input from the first step again. **Reset** abandons the round, which does not count toward your game total or average. **Stats** (from the main menu) shows your high score and average.

## Hardware

| Component | Notes |
|---|---|
| Arduino Uno | ATmega328P |
| Character LCD | 16-pin, run in 4-bit mode |
| Shift register | 8 outputs, driven by 3 control pins |
| LEDs | 8 total: 2 red, 2 green, 2 blue, 2 yellow, each with a 220 Ω resistor |
| Passive buzzer | Driven by Timer1 PWM |
| Analog joystick | Two analog axes plus a push-button |
| Push-button | Main ON/OFF button |
| 220 Ω resistors, wires, full-size breadboard | |

## Wiring

![Wiring diagram](docs/images/wiring_diagram.png)

| Function | Arduino pin |
|---|---|
| LCD RS | D2 |
| LCD E | D3 |
| LCD D4, D5, D6, D7 | D4, D5, D6, D7 |
| LCD contrast (V0) | via 1 kΩ + 2 kΩ network on D8 |
| Passive buzzer (Timer1 PWM, OC1A) | D9 |
| Shift register SRCLK (shift clock) | D10 |
| Shift register SER (serial data) | D12 |
| Shift register RCLK (latch) | D13 |
| Joystick vertical axis | A0 |
| Joystick horizontal axis | A1 |
| Joystick push-button | A2 |
| Main ON/OFF button | A3 |

## Software architecture

### Cooperative scheduler

A hardware timer fires a 1 ms tick (the GCD of all task periods). On each tick, `TimerISR()` runs every task whose period has elapsed. Each task is a small state machine that does a little work and returns immediately.

| Task | Period | Responsibility |
|---|---|---|
| Shift register | 1 ms | Shifts the current direction's LED pattern out to the shift register |
| Buzzer | 1 ms | Plays the tone for the current direction, and the game-over sounds |
| LCD / game flow | 1 ms | Menus, screens, scoring, game over, EEPROM updates, difficulty ramp |
| Joystick | 100 ms | Reads the axes, classifies the direction, checks input against the pattern |
| Button | 200 ms | Reads the ON/OFF and joystick buttons (the period doubles as a debounce) |
| Display (pattern playback) | 1000 ms, shrinking | Generates the next random step and plays the sequence back |

### Task communication

Tasks never call each other. They coordinate through shared flags and values (`gameON`, `gameRunning`, `gameReset`, `displayingPattern`, `gameOver`, `score`, `inputPos`, `direction`, `pattern[]`, and others), so each state machine only has to react to state it can read.

```mermaid
flowchart LR
    Button -->|gameON, gameReset,<br/>gameRunning, displayingStats| LCDtask[LCD / game flow]
    Joystick -->|inputPos, gameOver,<br/>cursorPosition| LCDtask
    LCDtask -->|displayingPattern,<br/>task period| Display
    Display -->|pattern step| Dir[direction]
    Joystick -->|live input echo| Dir
    Dir --> ShiftReg[Shift register] --> LEDs
    Dir --> Buzzer --> Speaker[Passive buzzer]
    LCDtask -->|gameOver, hs| Buzzer
    LCDtask --> Screen[LCD + EEPROM]
```

### State machines

**LCD / game flow** (the main state machine):

```mermaid
stateDiagram-v2
    [*] --> Off
    Off --> Menu: ON/OFF button
    Menu --> Off: ON/OFF button
    Menu --> Stats: select Stats
    Stats --> Menu: joystick press
    Menu --> ShowPattern: select Start
    ShowPattern --> WaitInput: pattern finished
    WaitInput --> ShowPattern: sequence correct (score + 1)
    WaitInput --> GameOver: wrong direction
    WaitInput --> PauseMenu: ON/OFF button
    PauseMenu --> WaitInput: Continue
    PauseMenu --> GameOver: Reset
    GameOver --> Menu: after about 3 s
```

**Button**, **Display** and **Buzzer**:

```mermaid
stateDiagram-v2
    direction LR
    state "Button" as B {
        [*] --> Unpressed
        Unpressed --> Pressed: ON/OFF pressed
        Pressed --> Unpressed: released
        Unpressed --> JoyPressed: joystick pressed
        JoyPressed --> Unpressed: released, navigate()
    }
```

```mermaid
stateDiagram-v2
    direction LR
    state "Display" as D {
        [*] --> Waiting
        Waiting --> Showing: displayingPattern, append random step
        Showing --> Waiting: all steps shown
    }
```

```mermaid
stateDiagram-v2
    direction LR
    state "Buzzer" as Z {
        [*] --> Running
        Running --> GameOverSound: gameOver
        GameOverSound --> Running: !gameOver
    }
```

- **Button:** the ON/OFF press has different meanings depending on the screen: power on, power off from the menu, or pause during play. A joystick press calls `navigate()` to select the highlighted item.
- **Display:** alternates "show step" and "blank" ticks so repeated directions are distinguishable. Its period is changed at run time to speed the game up.
- **Buzzer:** maps each direction to a tone, and plays one of two game-over sounds depending on whether a high score was set.
- **Shift register and Joystick** are single-loop state machines: one clocks out the LED pattern every millisecond, the other samples the joystick every 100 ms.

### Joystick decoding

The two axes are read with the 10-bit ADC. A direction is recognized only when one axis is pushed past a threshold (below 100 or above 950) while the other stays near center (500 to 600). This rejects diagonals and drift. Input is registered on the **return to neutral**, so holding the stick doesn't register repeated moves.

### Sound

| Direction | Tone |
|---|---|
| Up | 1500 Hz |
| Right | 2000 Hz |
| Down | 500 Hz |
| Left | 1000 Hz |

Tones come from Timer1 in Fast PWM mode (`ICR1` as TOP, prescaler 8), and the frequency is changed by recomputing TOP. The game-over sound is a descending step sequence (1000, 500, then 250 Hz). A new high score plays a rising and falling sweep instead.

### Persistent storage (EEPROM)

| Address | Contents |
|---|---|
| 0 | High score |
| 1 to 2 | Total games played |
| 3 to 4 | Total score (used for the lifetime average) |

Uninitialized cells (`0xFF`) are zeroed on first boot. If adding a new score would overflow the 16-bit total, the totals are reset.

## Design decisions

- **Non-blocking by design.** Splitting the game into independent periodic state machines let sound, LEDs, input and screens run concurrently on a single-threaded microcontroller.
- **Difficulty by rescheduling.** Speed is controlled by changing the display task's period on the fly (about 10% faster per round), rather than adding delay logic inside the pattern code.
- **Reliable input.** Edge-detected, cardinal-only joystick decoding avoids accidental repeats and diagonal misreads.
- **Consistent statistics.** The pause/reset path undoes the game count and score that were added at the start of the round, so abandoned games don't skew the average.
- **Pin economy.** The shift register turns 3 pins into 8 LED drivers, leaving the rest of the I/O for the LCD, buzzer, joystick and buttons.

## Building and flashing

The code uses AVR register-level programming with the Arduino `EEPROM` library, `stdlib.h` and `time.h` (for `rand()` / `srand()`), and a few helper headers (`timerISR.h`, `helper.h`, `periph.h`, `LCD.h`, `serialATmega.h`).

<!-- TODO: confirm and fill in your toolchain -->
1. Open the project in PlatformIO (or the Arduino IDE).
2. Select **Arduino Uno** as the board.
3. Build and upload over USB.

## Repository layout

```
simon-says-arduino/
├── README.md
├── src/
│   └── main.cpp            # tasks, state machines, game logic
├── include/                # timerISR.h, helper.h, periph.h, LCD.h, serialATmega.h
└── docs/
    └── images/             # wiring diagram, build photos, demo GIF
```

## What this project demonstrates

- Embedded C/C++ on an AVR with direct register access (ADC, Timer1 PWM, GPIO, EEPROM)
- Time-triggered scheduling and layered finite state machines
- Bit-banged serial output to a shift register
- Analog input decoding with thresholds, deadzones and edge detection
- Non-volatile storage with first-boot initialization and overflow protection
- Hardware integration and wiring: LCD with custom characters, buzzer, LEDs, joystick, buttons

## Future ideas

- Seed the random generator from floating-ADC noise so every power-up gets a different sequence
- Selectable difficulty modes
- A top-5 leaderboard in EEPROM
- Two-player mode
- A 3D-printed or laser-cut enclosure

## License

<!-- TODO: choose one (MIT is common for portfolio projects) -->
