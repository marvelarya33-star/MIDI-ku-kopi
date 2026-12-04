
#include <Arduino.h>
#include "USBAPI.h"
#include "PluggableUSB.h"
#include "MIDIUSB.h"
#include <stm32f1xx.h>
#include <math.h>

// ==================================================
// MIDI-ku-Kopi
// Angelet XTS690 - STM32F103C8T6
// 61 KEY + PANEL TOGGLE + USB LED + PITCH X + VOLUME
// ==================================================

// KEY MATRIX
const uint32_t rowPins[8] = {
    PC13, PC14, PC15, PA0,
    PA1, PA2, PA3, PA4
};

const uint32_t keyColPins[8] = {
    PA15, PB3, PB4, PB5,
    PB6, PB7, PB8, PB9
};

// PANEL MATRIX
const uint32_t panelColPins[8] = {
    PB12, PB13, PB14, PB15,
    PA8, PA9, PA10, PB11
};

// LED
const uint32_t USB_LED_PIN = PA7;

// ANALOG
const uint32_t PITCH_X_PIN = PB1;
const uint32_t POT_PIN = PA5;

// MIDI SETTINGS
const uint8_t MIDI_CHANNEL = 0;
const uint8_t VELOCITY = 100;
const uint8_t FIRST_KEY_NOTE = 36;
const uint8_t FIRST_PANEL_CC = 20;
const uint8_t VOLUME_CC = 7;
const uint8_t DEBOUNCE_LIMIT = 5;

const bool POT_INVERT = false;

// PITCH SETTINGS
const int ADC_MAX = 4095;
const int MIDI_CENTER = 8192;

// Dead zone ADC di sekitar titik tengah
const int PITCH_DEADZONE = 120;

// Filter pitch
const float PITCH_FILTER = 0.18f;
const int PITCH_STEP = 4;

// Arah X
const float X_DIRECTION = -1.0f;

// ==================================================
// GLOBAL STATUS
// ==================================================

uint8_t keyDebounce[8][8] = {};
bool keyState[8][8] = {};

uint8_t panelDebounce[8][8] = {};
bool panelState[8][8] = {};
bool panelToggleState[8][8] = {};

int centerX = 2048;

float filteredX = 2048.0f;
float filteredPot = 0.0f;

int lastPitchValue = -1;
int lastPotValue = -1;

bool midiDirty = false;

// ==================================================
// MIDI FUNCTIONS
// ==================================================

void sendNoteOn(uint8_t note) {
    if (note > 127) return;

    midiEventPacket_t packet = {
        0x09,
        (uint8_t)(0x90 | MIDI_CHANNEL),
        note,
        VELOCITY
    };

    MidiUSB.sendMIDI(packet);
    midiDirty = true;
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
    midiDirty = true;
}

void sendControlChange(uint8_t cc, uint8_t value) {
    midiEventPacket_t packet = {
        0x0B,
        (uint8_t)(0xB0 | MIDI_CHANNEL),
        cc,
        value
    };

    MidiUSB.sendMIDI(packet);
    midiDirty = true;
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
    midiDirty = true;
}

// ==================================================
// MATRIX SETUP
// ==================================================

void setupMatrix() {
    RCC->APB2ENR |= RCC_APB2ENR_AFIOEN;

    // Disable JTAG, preserve SWD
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

// ==================================================
// KEYBOARD SCAN
// ==================================================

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

                    uint8_t note = FIRST_KEY_NOTE + keyIndex;

                    if (pressed) sendNoteOn(note);
                    else sendNoteOff(note);
                }
            }
        }

        pinMode(rowPins[r], INPUT_PULLUP);
    }
}

// ==================================================
// PANEL BUTTON TOGGLE
// ==================================================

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

                    if (pressed) {
                        panelToggleState[r][c] =
                            !panelToggleState[r][c];

                        uint8_t buttonIndex = (r * 8) + c;
                        uint8_t cc = FIRST_PANEL_CC + buttonIndex;

                        sendControlChange(
                            cc,
                            panelToggleState[r][c] ? 127 : 0
                        );
                    }
                }
            }
        }

        pinMode(rowPins[r], INPUT_PULLUP);
    }
}

// ==================================================
// ANALOG READ
// ==================================================

int readAnalogAverage(uint32_t pin, uint8_t samples = 16) {
    uint32_t total = 0;

    for (uint8_t i = 0; i < samples; i++) {
        total += analogRead(pin);
    }

    return (int)(total / samples);
}

// ==================================================
// PITCH CALIBRATION - MEDIAN
// ==================================================

void calibratePitch() {
    const uint8_t COUNT = 101;
    int samples[COUNT];

    delay(1000);

    for (uint8_t i = 0; i < COUNT; i++) {
        samples[i] = analogRead(PITCH_X_PIN);
        delay(3);
    }

    // Sort samples
    for (uint8_t i = 1; i < COUNT; i++) {
        int key = samples[i];
        int j = i - 1;

        while (j >= 0 && samples[j] > key) {
            samples[j + 1] = samples[j];
            j--;
        }

        samples[j + 1] = key;
    }

    centerX = samples[COUNT / 2];

    filteredX = (float)centerX;

    lastPitchValue = -1;
}

// ==================================================
// PITCH BEND CALCULATION
// ==================================================

int calculatePitch(int raw) {
    int delta = raw - centerX;

    // Stable center dead zone
    if (abs(delta) <= PITCH_DEADZONE) {
        return MIDI_CENTER;
    }

    float axis;

    if (delta > 0) {
        int range = ADC_MAX - centerX - PITCH_DEADZONE;

        if (range < 1) range = 1;

        axis = (float)(delta - PITCH_DEADZONE) / range;
    } else {
        int range = centerX - PITCH_DEADZONE;

        if (range < 1) range = 1;

        axis = (float)(delta + PITCH_DEADZONE) / range;
    }

    axis = constrain(axis, -1.0f, 1.0f);
    axis *= X_DIRECTION;

    if (axis >= 0.0f) {
        return MIDI_CENTER + (int)(axis * 8191.0f);
    }

    return MIDI_CENTER + (int)(axis * 8192.0f);
}

// ==================================================
// PITCH SCAN - X ONLY
// ==================================================

void scanPitchX() {
    int raw = readAnalogAverage(PITCH_X_PIN, 20);

    filteredX +=
        ((float)raw - filteredX) * PITCH_FILTER;

    int pitchValue =
        calculatePitch((int)(filteredX + 0.5f));

    if (lastPitchValue < 0 ||
        abs(pitchValue - lastPitchValue) >= PITCH_STEP ||
        (pitchValue == MIDI_CENTER &&
         lastPitchValue != MIDI_CENTER)) {

        sendPitchBend((uint16_t)pitchValue);
        lastPitchValue = pitchValue;
    }
}

// ==================================================
// VOLUME PA5 - CC7
// ==================================================

void scanPotentiometer() {
    int raw = readAnalogAverage(POT_PIN, 16);

    filteredPot +=
        ((float)raw - filteredPot) * 0.30f;

    float normalized = filteredPot / 4095.0f;

    normalized = constrain(normalized, 0.0f, 1.0f);

    if (POT_INVERT) {
        normalized = 1.0f - normalized;
    }

    int volumeValue = constrain(
        (int)(normalized * 127.0f + 0.5f),
        0,
        127
    );

    if (lastPotValue < 0 ||
        abs(volumeValue - lastPotValue) >= 1) {

        sendControlChange(
            VOLUME_CC,
            (uint8_t)volumeValue
        );

        lastPotValue = volumeValue;
    }
}

// ==================================================
// USB LED
// ==================================================

void updateUSBLED() {
    digitalWrite(
        USB_LED_PIN,
        USB_Running() ? HIGH : LOW
    );
}

// ==================================================
// SETUP
// ==================================================

void setup() {
    pinMode(USB_LED_PIN, OUTPUT);
    digitalWrite(USB_LED_PIN, LOW);

    analogReadResolution(12);

    pinMode(PITCH_X_PIN, INPUT_ANALOG);
    pinMode(POT_PIN, INPUT_ANALOG);

    MidiUSB.available();
    USB_Begin();

    while (!USB_Running()) {
        digitalWrite(USB_LED_PIN, LOW);
        delay(5);
    }

    setupMatrix();

    calibratePitch();

    int initialPot =
        readAnalogAverage(POT_PIN, 16);

    filteredPot = (float)initialPot;
    lastPotValue = -1;

    sendPitchBend(MIDI_CENTER);

    midiDirty = true;
    MidiUSB.flush();
    midiDirty = false;

    lastPitchValue = MIDI_CENTER;
}

// ==================================================
// MAIN LOOP
// ==================================================

void loop() {
    midiEventPacket_t packet;

    do {
        packet = MidiUSB.read();
    } while (packet.header != 0);

    scanKeyboard();
    scanPanelButtons();

    scanPitchX();
    scanPotentiometer();

    if (midiDirty) {
        MidiUSB.flush();
        midiDirty = false;
    }

    updateUSBLED();

    delay(1);
}
