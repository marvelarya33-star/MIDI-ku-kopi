# MIDI-ku-Kopi

Firmware pengembangan USB-MIDI untuk keyboard
Angelet XTS690 menggunakan STM32F103C8T6.

## Target perangkat

- STM32F103C8T6
- USB Type-C
- Keyboard 61 tuts
- USB-MIDI ke HP atau komputer

## Fitur proyek

1. USB-MIDI
2. Pemindaian matriks 61 tuts
3. Tombol panel keyboard
4. Pitch-bend melalui joystick X
5. LED indikator USB

## Pin penting

- USB D- : PA11
- USB D+ : PA12
- LED USB: PA7
- Pitch-bend X: PB1

## Catatan

Firmware ini dikembangkan bertahap.
Pemetaan nada MIDI harus dikonfirmasi sebelum
pengujian akhir seluruh tuts.

## Pengembangan

Setiap perubahan firmware dan pemetaan pin
dicatat dalam dokumentasi folder docs.
