
#include <Arduino.h>
#include "USBAPI.h"
#include "PluggableUSB.h"
#include "MIDIUSB.h"
#include <stm32f1xx.h>

// ==================================================
// MIDI-ku-kopi
// Angelet XTS690 - STM32F103C8T6
// ==================================================

// ---------------- PIN MATRIX ----------------------

// 8 jalur baris bersama
const uint32_t rowPins[8] = {
    PC13, PC14, PC15, PA0,
    PA1, PA2, PA3, PA4
};

// 8 kolom keyboard (61 tuts)
const uint32_t keyColPins[8] = {
    PA15, PB3, PB4, PB5,
    PB6, PB7, PB8, PB9
};

// 8 kolom tombol panel
const uint32_t panelColPins[8] = {
    PB12, PB13, PB14, PB15,
    PA8, PA9, PA10, PB11
};

// LED USB dan joystick pitch-bend
const uint32_t USB_LED_PIN = PA7;
const uint32_t PITCH_PIN = PB1;

// ---------------- PENGATURAN MIDI -----------------

const uint8_t MIDI_CHANNEL = 0;
const uint8_t VELOCITY = 100;

// PENTING:
// 36 adalah nilai sementara (MIDI C2).
// Ubah setelah nada tuts paling kiri dipastikan.
const uint8_t FIRST_KEY_NOTE = 36;

// Tombol panel mengirim CC nomor 20 sampai 83.
const uint8_t FIRST_PANEL_CC = 20;

// Debounce tombol
const uint8_t DEBOUNCE_LIMIT = 5;

// ---------------- STATUS TOMBOL -------------------

uint8_t keyDebounce[8][8] = {};
bool keyState[8][8] = {};

uint8_t panelDebounce[8][8] = {};
bool panelState[8][8] = {};

// ---------------- STATUS PITCH-BEND ---------------

uint16_t lastPitchValue = 0xFFFF;

// ---------------- FUNGSI MIDI ---------------------

void sendNoteOn(uint8_t note) {
    if (note > 127) return;

    midiEventPacket_t packet = {
        0x09,
        (uint8_t)(0x90 | MIDI_CHANNEL),
        note,
        VELOCITY
    };

    MidiUSB.sendMIDI(packet);
}

void sendNoteOff(uint8_t note) {
    if (note > 127) return;

    midiEventPacket_t packet = {
        0x08,
        (uint8_t)(0x80 | MIDI_CHANNEL),
        note,
        0
    };

    MidiUSB.sendMIDI(packet);
}

void sendControlChange(uint8_t cc, uint8_t value) {
    if (cc > 127) return;

    midiEventPacket_t packet = {
        0x0B,
        (uint8_t)(0xB0 | MIDI_CHANNEL),
        cc,
        value
    };

    MidiUSB.sendMIDI(packet);
}

void sendPitchBend(uint16_t value) {
    value = constrain(value, 0, 16383);

    midiEventPacket_t packet = {
        0x0E,
        (uint8_t)(0xE0 | MIDI_CHANNEL),
        (uint8_t)(value & 0x7F),
        (uint8_t)((value >> 7) & 0x7F)
    };

    MidiUSB.sendMIDI(packet);
}

// ---------------- SETUP MATRIX --------------------

void setupMatrix() {

    // Nonaktifkan JTAG, pertahankan SWD.
    // PA15, PB3, dan PB4 diperlukan untuk matrix.
    RCC->APB2ENR |= RCC_APB2ENR_AFIOEN;

    AFIO->MAPR =
        (AFIO->MAPR & ~(0x7UL << 24)) |
        (0x2UL << 24);

    // Semua baris awalnya sebagai input pull-up.
    for (uint8_t r = 0; r < 8; r++) {
        pinMode(rowPins[r], INPUT_PULLUP);
    }

    // Kolom keyboard dan panel.
    for (uint8_t c = 0; c < 8; c++) {
        pinMode(keyColPins[c], INPUT_PULLUP);
        pinMode(panelColPins[c], INPUT_PULLUP);
    }
}

// ---------------- SCAN KEYBOARD -------------------

void scanKeyboard() {

    for (uint8_t r = 0; r < 8; r++) {

        // Aktifkan satu baris.
        pinMode(rowPins[r], OUTPUT_OPEN_DRAIN);
        digitalWrite(rowPins[r], LOW);

        delayMicroseconds(100);

        for (uint8_t c = 0; c < 8; c++) {

            uint8_t keyIndex = (r * 8) + c;

            // Keyboard menggunakan 61 posisi.
            if (keyIndex >= 61) continue;

            bool pressed =
                (digitalRead(keyColPins[c]) == LOW);

            if (pressed == keyState[r][c]) {

                keyDebounce[r][c] = 0;

            } else {

                if (keyDebounce[r][c] < DEBOUNCE_LIMIT) {
                    keyDebounce[r][c]++;
                }

                if (keyDebounce[r][c] >= DEBOUNCE_LIMIT) {

                    keyState[r][c] = pressed;
                    keyDebounce[r][c] = 0;

                    uint8_t note =
                        FIRST_KEY_NOTE + keyIndex;

                    if (pressed) {
                        sendNoteOn(note);
                    } else {
                        sendNoteOff(note);
                    }
                }
            }
        }

        // Lepaskan baris sebelum pindah.
        pinMode(rowPins[r], INPUT_PULLUP);
    }
}

// ---------------- SCAN TOMBOL PANEL ----------------

void scanPanelButtons() {

    for (uint8_t r = 0; r < 8; r++) {

        pinMode(rowPins[r], OUTPUT_OPEN_DRAIN);
        digitalWrite(rowPins[r], LOW);

        delayMicroseconds(100);

        for (uint8_t c = 0; c < 8; c++) {

            bool pressed =
                (digitalRead(panelColPins[c]) == LOW);

            if (pressed == panelState[r][c]) {

                panelDebounce[r][c] = 0;

            } else {

                if (panelDebounce[r][c] < DEBOUNCE_LIMIT) {
                    panelDebounce[r][c]++;
                }

                if (panelDebounce[r][c] >= DEBOUNCE_LIMIT) {

                    panelState[r][c] = pressed;
                    panelDebounce[r][c] = 0;

                    uint8_t buttonIndex = (r * 8) + c;
                    uint8_t cc =
                        FIRST_PANEL_CC + buttonIndex;

                    sendControlChange(
                        cc,
                        pressed ? 127 : 0
                    );
                }
            }
        }

        pinMode(rowPins[r], INPUT_PULLUP);
    }
}

// ---------------- PITCH-BEND -----------------------

void scanPitchBend() {

    uint16_t raw = analogRead(PITCH_PIN);

    // ADC STM32 12-bit: 0 sampai 4095.
    uint16_t pitchValue =
        map(raw, 0, 4095, 0, 16383);

    // Kirim jika perubahan cukup besar.
    if (lastPitchValue == 0xFFFF ||
        abs((int)pitchValue - (int)lastPitchValue) > 3) {

        sendPitchBend(pitchValue);
        lastPitchValue = pitchValue;
    }
}

// ---------------- SETUP UTAMA ---------------------

void setup() {

    // LED indikator USB.
    pinMode(USB_LED_PIN, OUTPUT);
    digitalWrite(USB_LED_PIN, LOW);

    // Joystick X sebagai input analog.
    pinMode(PITCH_PIN, INPUT_ANALOG);
    analogReadResolution(12);

    // Inisialisasi MIDI USB.
    MidiUSB.available();

    // Siapkan matrix keyboard dan panel.
    setupMatrix();

    // Mulai USB.
    USB_Begin();

    // Tunggu sampai USB terdeteksi.
    while (!USB_Running()) {
        digitalWrite(USB_LED_PIN, LOW);
        delay(5);
    }

    digitalWrite(USB_LED_PIN, HIGH);
}

// ---------------- LOOP UTAMA -----------------------

void loop() {

    // Baca paket MIDI masuk agar endpoint tetap terlayani.
    midiEventPacket_t packet;

    do {
        packet = MidiUSB.read();
    } while (packet.header != 0);

    // Pindai seluruh tuts keyboard.
    scanKeyboard();

    // Pindai tombol panel.
    scanPanelButtons();

    // Baca joystick pitch-bend.
    scanPitchBend();

    // Kirim paket MIDI.
    MidiUSB.flush();

    // LED mengikuti status koneksi USB.
    digitalWrite(
        USB_LED_PIN,
        USB_Running() ? HIGH : LOW
    );

    delay(1);
}
