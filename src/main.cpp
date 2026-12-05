
#include <Arduino.h>
#include "USBAPI.h"
#include "PluggableUSB.h"
#include "MIDIUSB.h"
#include <stm32f1xx.h>

// ==================================================
// MIDI-ku-Kopi
// Angelet XTS690 - STM32F103C8T6
// 61 KEY + PANEL + USB LED + PITCH BEND + VOLUME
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

// USB LED
const uint32_t USB_LED_PIN = PA7;

// JOYSTICK
const uint32_t PITCH_X_PIN = PB1; // VRx
const bool PITCH_INVERT = false;
const int PITCH_DEADBAND = 35;

// VOLUME
const uint32_t POT_PIN = PA5;
const uint8_t VOLUME_CC = 7;
const bool POT_INVERT = false;

// MIDI SETTINGS
const uint8_t MIDI_CHANNEL = 0;
const uint8_t VELOCITY = 100;
const uint8_t FIRST_KEY_NOTE = 36;
const uint8_t FIRST_PANEL_CC = 20;
const uint8_t DEBOUNCE_LIMIT = 5;

// ==================================================
// STATUS
// ==================================================

uint8_t keyDebounce[8][8] = {};
bool keyState[8][8] = {};

uint8_t panelDebounce[8][8] = {};
bool panelState[8][8] = {};
bool panelToggleState[8][8] = {};

int lastPitchValue = -1;
int lastPotValue = -1;

int pitchCenterRaw = 2048;

float filteredPot = 0.0f;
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
// PITCH BEND - CENTER CALIBRATION
// ==================================================

void calibratePitchCenter() {
    delay(300);

    pitchCenterRaw = readAnalogAverage(PITCH_X_PIN, 64);
    pitchCenterRaw = constrain(pitchCenterRaw, 100, 3995);

    lastPitchValue = 8192;
    sendPitchBend(8192);
}

void scanPitchX() {
    int raw = readAnalogAverage(PITCH_X_PIN, 12);

    int pitchValue = 8192;

    int lowLimit = pitchCenterRaw - PITCH_DEADBAND;
    int highLimit = pitchCenterRaw + PITCH_DEADBAND;

    if (raw < lowLimit) {
        int denominator = max(1, lowLimit);
        pitchValue = map(raw, 0, denominator, 0, 8192);
    }
    else if (raw > highLimit) {
        int denominator = max(1, 4095 - highLimit);
        pitchValue = 8192 +
            map(raw - highLimit, 0, denominator, 0, 8191);
    }

    pitchValue = constrain(pitchValue, 0, 16383);

    if (PITCH_INVERT) {
        pitchValue = 16383 - pitchValue;
    }

    if (abs(pitchValue - lastPitchValue) >= 8) {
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

    int initialPot = readAnalogAverage(POT_PIN, 16);
    filteredPot = (float)initialPot;

    lastPotValue = -1;

    calibratePitchCenter();

    MidiUSB.flush();
    midiDirty = false;

    digitalWrite(USB_LED_PIN, HIGH);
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
