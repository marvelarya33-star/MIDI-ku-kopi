#include <Arduino.h>
#include "USBAPI.h"
#include "PluggableUSB.h"
#include "MIDIUSB.h"
#include <stm32f1xx.h>
#include <math.h>

// ==================================================
// MIDI-ku-kopi
// Angelet XTS690 - STM32F103C8T6
// 61 KEY + PANEL + USB LED + 2 AXIS PITCH BEND
// ==================================================

const uint32_t rowPins[8] = {
    PC13, PC14, PC15, PA0,
    PA1, PA2, PA3, PA4
};

const uint32_t keyColPins[8] = {
    PA15, PB3, PB4, PB5,
    PB6, PB7, PB8, PB9
};

const uint32_t panelColPins[8] = {
    PB12, PB13, PB14, PB15,
    PA8, PA9, PA10, PB11
};

const uint32_t USB_LED_PIN = PA7;

// Joystick
const uint32_t PITCH_X_PIN = PB1;  // Hijau
const uint32_t PITCH_Y_PIN = PB0;  // Kuning

// ---------------- MIDI -----------------------------

const uint8_t MIDI_CHANNEL = 0;
const uint8_t VELOCITY = 100;

const uint8_t FIRST_KEY_NOTE = 36;
const uint8_t FIRST_PANEL_CC = 20;

const uint8_t DEBOUNCE_LIMIT = 5;

// ---------------- PITCH BEND ----------------------

const uint16_t PITCH_CENTER = 8192;
const float DEADZONE = 0.06f;
const float FILTER_AMOUNT = 0.12f;

// Arah: kanan dan atas = positif; kiri dan bawah = negatif.
// Jika arah salah setelah diuji, ubah tanda sumbu yang bersangkutan.
const float X_DIRECTION = 1.0f;
const float Y_DIRECTION = -1.0f;

// ---------------- STATUS --------------------------

uint8_t keyDebounce[8][8] = {};
bool keyState[8][8] = {};

uint8_t panelDebounce[8][8] = {};
bool panelState[8][8] = {};

uint16_t centerX = 2048;
uint16_t centerY = 2048;

float filteredX = 0.0f;
float filteredY = 0.0f;

uint16_t lastPitchValue = 0xFFFF;

// ---------------- MIDI FUNCTIONS ------------------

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

// ---------------- MATRIX SETUP --------------------

void setupMatrix() {
    RCC->APB2ENR |= RCC_APB2ENR_AFIOEN;

    AFIO->MAPR =
        (AFIO->MAPR & ~(0x7UL << 24)) |
        (0x2UL << 24);

    for (uint8_t r = 0; r < 8; r++) {
        pinMode(rowPins[r], INPUT_PULLUP);
    }

    for (uint8_t c = 0; c < 8; c++) {
        pinMode(keyColPins[c], INPUT_PULLUP);
        pinMode(panelColPins[c], INPUT_PULLUP);
    }
}

// ---------------- KEYBOARD SCAN -------------------

void scanKeyboard() {
    for (uint8_t r = 0; r < 8; r++) {
        pinMode(rowPins[r], OUTPUT_OPEN_DRAIN);
        digitalWrite(rowPins[r], LOW);

        delayMicroseconds(100);

        for (uint8_t c = 0; c < 8; c++) {
            uint8_t keyIndex = (r * 8) + c;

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

        pinMode(rowPins[r], INPUT_PULLUP);
    }
}

// ---------------- PANEL SCAN ----------------------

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

// ---------------- JOYSTICK CALIBRATION ------------

void calibratePitchBend() {
    uint32_t totalX = 0;
    uint32_t totalY = 0;

    // Tuas wajib di posisi tengah saat STM32 dinyalakan.
    delay(300);

    for (uint16_t i = 0; i < 128; i++) {
        totalX += analogRead(PITCH_X_PIN);
        totalY += analogRead(PITCH_Y_PIN);
        delay(3);
    }

    centerX = totalX / 128;
    centerY = totalY / 128;

    filteredX = 0.0f;
    filteredY = 0.0f;
    lastPitchValue = 0xFFFF;
}

// ---------------- NORMALIZE AXIS ------------------

float normalizeAxis(int raw, int center) {
    int difference = raw - center;
    float range;

    if (difference >= 0) {
        range = 4095.0f - center;
    } else {
        range = (float)center;
    }

    if (range < 1.0f) return 0.0f;

    float value = (float)difference / range;

    if (value > 1.0f) value = 1.0f;
    if (value < -1.0f) value = -1.0f;

    return value;
}

// ---------------- PITCH BEND SCAN -----------------

void scanPitchBend() {
    int rawX = analogRead(PITCH_X_PIN);
    int rawY = analogRead(PITCH_Y_PIN);

    float x = normalizeAxis(rawX, centerX) * X_DIRECTION;
    float y = normalizeAxis(rawY, centerY) * Y_DIRECTION;

    filteredX += (x - filteredX) * FILTER_AMOUNT;
    filteredY += (y - filteredY) * FILTER_AMOUNT;

    // Gunakan sumbu yang gerakannya paling besar.
    // Dengan demikian satu arah penuh tidak dibagi dua.
    float combined;

    if (fabsf(filteredX) >= fabsf(filteredY)) {
        combined = filteredX;
    } else {
        combined = filteredY;
    }

    if (combined > 1.0f) combined = 1.0f;
    if (combined < -1.0f) combined = -1.0f;

    if (fabsf(combined) < DEADZONE) {
        combined = 0.0f;
    } else if (combined > 0.0f) {
        combined = (combined - DEADZONE) / (1.0f - DEADZONE);
    } else {
        combined = (combined + DEADZONE) / (1.0f - DEADZONE);
    }

    int pitchValue =
        PITCH_CENTER + (int)(combined * 8191.0f);

    pitchValue = constrain(pitchValue, 0, 16383);

    if (lastPitchValue == 0xFFFF ||
        abs(pitchValue - (int)lastPitchValue) > 8) {

        sendPitchBend((uint16_t)pitchValue);
        lastPitchValue = pitchValue;
    }
}

// ---------------- MAIN SETUP ----------------------

void setup() {
    pinMode(USB_LED_PIN, OUTPUT);
    digitalWrite(USB_LED_PIN, LOW);

    analogReadResolution(12);

    pinMode(PITCH_X_PIN, INPUT_ANALOG);
    pinMode(PITCH_Y_PIN, INPUT_ANALOG);

    calibratePitchBend();

    MidiUSB.available();

    setupMatrix();

    USB_Begin();

    while (!USB_Running()) {
        digitalWrite(USB_LED_PIN, LOW);
        delay(5);
    }

    digitalWrite(USB_LED_PIN, HIGH);
}

// ---------------- MAIN LOOP -----------------------

void loop() {
    midiEventPacket_t packet;

    do {
        packet = MidiUSB.read();
    } while (packet.header != 0);

    scanKeyboard();
    scanPanelButtons();
    scanPitchBend();

    MidiUSB.flush();

    digitalWrite(
        USB_LED_PIN,
        USB_Running() ? HIGH : LOW
    );

    delay(1);
}
