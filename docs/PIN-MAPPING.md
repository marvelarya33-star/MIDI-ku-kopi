# PIN MAPPING
## Angelet XTS690 - STM32F103C8T6

### ROW bersama

| ROW | Pin STM32 |
|---|---|
| ROW 1 | PC13 |
| ROW 2 | PC14 |
| ROW 3 | PC15 |
| ROW 4 | PA0 |
| ROW 5 | PA1 |
| ROW 6 | PA2 |
| ROW 7 | PA3 |
| ROW 8 | PA4 |

### Kolom keyboard 61 tuts

| Kolom | Pin STM32 |
|---|---|
| KEY 1 | PA15 |
| KEY 2 | PB3 |
| KEY 3 | PB4 |
| KEY 4 | PB5 |
| KEY 5 | PB6 |
| KEY 6 | PB7 |
| KEY 7 | PB8 |
| KEY 8 | PB9 |

### Kolom tombol panel

| Kolom | Pin STM32 |
|---|---|
| PANEL 1 | PB12 |
| PANEL 2 | PB13 |
| PANEL 3 | PB14 |
| PANEL 4 | PB15 |
| PANEL 5 | PA8 |
| PANEL 6 | PA9 |
| PANEL 7 | PA10 |
| PANEL 8 | PB11 |

Catatan: jalur PANEL 8 menggunakan jumper PCB
menuju PB11. Jangan gunakan PB10 atau PA11.

### Fungsi tambahan

| Fungsi | Pin |
|---|---|
| LED USB | PA7 |
| Pitch-bend X | PB1 |
| USB D- | PA11 |
| USB D+ | PA12 |

### LED

PA7 -> resistor 220-330 ohm -> anoda LED.
Katoda LED -> GND.

### Pitch-bend

PB1 menerima sinyal analog joystick X.
Gunakan catu 3.3V dan GND.
Jangan masukkan tegangan 5V ke pin ADC.
