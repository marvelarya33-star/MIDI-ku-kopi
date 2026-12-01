#include <Arduino.h>
#include "USBAPI.h"
#include "PluggableUSB.h"
#include "MIDIUSB.h"
#include <stm32f1xx.h>

// ==================================================
// MIDI-ku-kopi
// Angelet XTS690 - STM32F103C8T6
// ==================================================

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

// LED USB dan dua sumbu joystick
const uint32_t USB_LED_PIN = PA7;
const uint32_t PITCH_X_PIN = PB1; // Kabel hijau VRx
const uint32_t PITCH_Y_PIN = PB0; // Kabel kuning VRy

// ---------------- PENGATURAN MIDI -----------------

const uint8_t MIDI_CHANNEL = 0;
const uint8_t VELOCITY = 100;

const uint8_t FIRST_KEY_NOTE = 36;
const uint8_t FIRST_PANEL_CC = 20;
const uint8_t DEBOUNCE_LIMIT = 5;

// Pengaturan pitch bend
const uint16_t PITCH_DEADZONE = 70;
const uint16_t PITCH_MAX_RANGE = 1800;

// ---------------- STATUS TOMBOL -------------------

uint8_t keyDebounce[8][8] = {};
bool keyState[8][8] = {};

uint8_t panelDebounce[8][8] = {};
bool panelState[8][8] = {};

// ---------------- STATUS PITCH-BEND ---------------

int32_t pitchCenterX = 2048;
int32_t pitchCenterY = 2048;

int32_t filteredPitch = 8192;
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

// ---------------- KALIBRASI JOYSTICK ----------------

void calibratePitchBend() {
    uint32_t totalX = 0;
    uint32_t totalY = 0;

    // Joystick harus dilepas dan berada di tengah
    delay(300);

    for (uint8_t i = 0; i < 64; i++) {
        totalX += analogRead(PITCH_X_PIN);
        totalY += analogRead(PITCH_Y_PIN);
        delay(5);
    }

    pitchCenterX = totalX / 64;
    pitchCenterY = totalY / 64;

    filteredPitch = 8192;
    lastPitchValue = 0xFFFF;
}

// ---------------- SETUP MATRIX --------------------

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

// ---------------- SCAN KEYBOARD -------------------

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

// ---------------- PITCH-BEND DUA SUMBU --------------

void scanPitchBend() {
    int32_t rawX = analogRead(PITCH_X_PIN);
    int32_t rawY = analogRead(PITCH_Y_PIN);

    int32_t deltaX = rawX - pitchCenterX;
    int32_t deltaY = rawY - pitchCenterY;

    // Pilih sumbu dengan gerakan paling besar.
    // Cara ini mencegah gerakan diagonal saling meniadakan.
    int32_t delta;

    if (abs(deltaX) >= abs(deltaY)) {
        delta = deltaX;
    } else {
        delta = deltaY;
    }

    int32_t targetPitch = 8192;

    if (abs(delta) > PITCH_DEADZONE) {
        int32_t range;

        if (delta > 0) {
            range = 4095 - (
                abs(deltaX) >= abs(deltaY)
                ? pitchCenterX : pitchCenterY
            );
        } else {
            range = (
                abs(deltaX) >= abs(deltaY)
                ? pitchCenterX : pitchCenterY
            );
        }

        if (range < 1) range = 1;

        int32_t adjusted =
            abs(delta) - PITCH_DEADZONE;

        int32_t usableRange =
            range - PITCH_DEADZONE;

        if (usableRange < 1) usableRange = 1;

        adjusted = constrain(
            adjusted, 0, usableRange
        );

        int32_t bend =
            adjusted * 8191 / usableRange;

        if (delta > 0) {
            targetPitch = 8192 + bend;
        } else {
            targetPitch = 8192 - bend;
        }
    }

    targetPitch = constrain(targetPitch, 0, 16383);

    // Penyaringan agar pembacaan lebih halus
    filteredPitch =
        (filteredPitch * 3 + targetPitch) / 4;

    uint16_t pitchValue = filteredPitch;

    if (lastPitchValue == 0xFFFF ||
        abs((int)pitchValue - (int)lastPitchValue) > 3) {

        sendPitchBend(pitchValue);
        lastPitchValue = pitchValue;
    }
}

// ---------------- SETUP UTAMA ---------------------

void setup() {
    pinMode(USB_LED_PIN, OUTPUT);
    digitalWrite(USB_LED_PIN, LOW);

    pinMode(PITCH_X_PIN, INPUT_ANALOG);
    pinMode(PITCH_Y_PIN, INPUT_ANALOG);

    analogReadResolution(12);

    setupMatrix();

    // Kalibrasi saat joystick diam di tengah
    calibratePitchBend();

    MidiUSB.available();

    USB_Begin();

    while (!USB_Running()) {
        digitalWrite(USB_LED_PIN, LOW);
        delay(5);
    }

    digitalWrite(USB_LED_PIN, HIGH);
}

// ---------------- LOOP UTAMA -----------------------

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
