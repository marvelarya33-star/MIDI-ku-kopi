
#include <Arduino.h>
#include "USBAPI.h"
#include "PluggableUSB.h"
#include "MIDIUSB.h"
#include <stm32f1xx.h>
#include <math.h>

// ==================================================
// MIDI-ku-Kopi
// Angelet XTS690 - STM32F103C8T6
// 61 KEY + PANEL TOGGLE + USB LED + JOYSTICK + VOLUME
// ==================================================

// ---------------- KEY MATRIX ----------------------

const uint32_t rowPins[8] = {
    PC13, PC14, PC15, PA0,
    PA1, PA2, PA3, PA4
};

const uint32_t keyColPins[8] = {
    PA15, PB3, PB4, PB5,
    PB6, PB7, PB8, PB9
};

// ---------------- PANEL MATRIX --------------------

const uint32_t panelColPins[8] = {
    PB12, PB13, PB14, PB15,
    PA8, PA9, PA10, PB11
};

// ---------------- USB LED -------------------------

const uint32_t USB_LED_PIN = PA7;

// ---------------- JOYSTICK ------------------------

const uint32_t PITCH_X_PIN = PB1; // VRx
const uint32_t PITCH_Y_PIN = PB0; // VRy

// ---------------- VOLUME --------------------------

const uint32_t POT_PIN = PA5;
const uint8_t VOLUME_CC = 7;
const bool POT_INVERT = false;

// ---------------- MIDI ----------------------------

const uint8_t MIDI_CHANNEL = 0;
const uint8_t VELOCITY = 100;

const uint8_t FIRST_KEY_NOTE = 36;
const uint8_t FIRST_PANEL_CC = 20;

const uint8_t DEBOUNCE_LIMIT = 5;

// ---------------- JOYSTICK SETTINGS ---------------

const float X_DEADZONE = 0.035f;
const float Y_DEADZONE = 0.10f;
const float FILTER_AMOUNT = 0.30f;

const float X_DIRECTION = -1.0f;
const float Y_DIRECTION = 1.0f;

const uint8_t MODULATION_CC = 1;

// ---------------- STATUS --------------------------

uint8_t keyDebounce[8][8] = {};
bool keyState[8][8] = {};

uint8_t panelDebounce[8][8] = {};
bool panelState[8][8] = {};

// Panel toggle memory
bool panelToggleState[8][8] = {};

uint16_t centerX = 2048;
uint16_t centerY = 2048;

float filteredX = 0.0f;
float filteredY = 0.0f;
float filteredPot = 0.0f;

int lastPitchValue = -1;
int lastModValue = -1;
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

    // Disable JTAG, preserve SWD.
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
// PANEL BUTTON SCAN - TRUE TOGGLE
// One press = ON
// Next press = OFF
// Release = NO MIDI MESSAGE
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

                    // Only toggle when a new press occurs.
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
// ANALOG HELPERS
// ==================================================

int readAnalogAverage(uint32_t pin, uint8_t samples = 16) {
    uint32_t total = 0;

    for (uint8_t i = 0; i < samples; i++) {
        total += analogRead(pin);
    }

    return (int)(total / samples);
}

// ==================================================
// JOYSTICK CALIBRATION
// Joystick must remain centered during startup.
// ==================================================

void calibrateJoystick() {
    uint32_t totalX = 0;
    uint32_t totalY = 0;

    delay(1000);

    for (uint16_t i = 0; i < 200; i++) {
        totalX += analogRead(PITCH_X_PIN);
        totalY += analogRead(PITCH_Y_PIN);
        delay(3);
    }

    centerX = totalX / 200;
    centerY = totalY / 200;

    filteredX = 0.0f;
    filteredY = 0.0f;

    lastPitchValue = -1;
    lastModValue = -1;
}

// ==================================================
// NORMALIZE ANALOG AXIS
// ==================================================

float normalizeAxis(int raw, int center) {
    int difference = raw - center;

    if (difference < 0) {
        if (center < 100) return 0.0f;

        float value =
            (float)difference / (float)center;

        return constrain(value, -1.0f, 0.0f);
    }

    int positiveRange = 4095 - center;

    if (positiveRange < 100) return 0.0f;

    float value =
        (float)difference / (float)positiveRange;

    return constrain(value, 0.0f, 1.0f);
}

float applyDeadzone(float value, float deadzone) {
    if (fabsf(value) <= deadzone) return 0.0f;

    if (value > 0.0f) {
        return (value - deadzone) / (1.0f - deadzone);
    }

    return (value + deadzone) / (1.0f - deadzone);
}

// ==================================================
// JOYSTICK SCAN
// VRx = PITCH BEND
// VRy = MODULATION CC1
// ==================================================

void scanJoystick() {
    int rawX = readAnalogAverage(PITCH_X_PIN, 16);
    int rawY = readAnalogAverage(PITCH_Y_PIN, 16);

    float x = normalizeAxis(rawX, centerX) * X_DIRECTION;
    float y = normalizeAxis(rawY, centerY) * Y_DIRECTION;

    filteredX +=
        (x - filteredX) * FILTER_AMOUNT;

    filteredY +=
        (y - filteredY) * FILTER_AMOUNT;

    float pitchAxis =
        applyDeadzone(filteredX, X_DEADZONE);

    float modAxis =
        applyDeadzone(filteredY, Y_DEADZONE);

    // PITCH BEND: 0 - 16383
    // Center = 8192

    int pitchValue = 8192;

    if (pitchAxis >= 0.0f) {
        pitchValue +=
            (int)(pitchAxis * 8191.0f);
    } else {
        pitchValue +=
            (int)(pitchAxis * 8192.0f);
    }

    pitchValue = constrain(pitchValue, 0, 16383);

    if (lastPitchValue < 0 ||
        abs(pitchValue - lastPitchValue) >= 2) {

        sendPitchBend((uint16_t)pitchValue);
        lastPitchValue = pitchValue;
    }

    // MODULATION CC1
    // VRy positive movement = modulation

    float modLevel =
        (modAxis > 0.0f) ? modAxis : 0.0f;

    int modValue = constrain(
        (int)(modLevel * 127.0f + 0.5f),
        0,
        127
    );

    if (lastModValue < 0 ||
        abs(modValue - lastModValue) >= 1) {

        sendControlChange(
            MODULATION_CC,
            (uint8_t)modValue
        );

        lastModValue = modValue;
    }
}

// ==================================================
// VOLUME SCAN
// PA5 -> CC7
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
// MAIN SETUP
// ==================================================

void setup() {
    pinMode(USB_LED_PIN, OUTPUT);
    digitalWrite(USB_LED_PIN, LOW);

    MidiUSB.available();
    USB_Begin();

    while (!USB_Running()) {
        digitalWrite(USB_LED_PIN, LOW);
        delay(5);
    }

    setupMatrix();

    analogReadResolution(12);

    pinMode(PITCH_X_PIN, INPUT_ANALOG);
    pinMode(PITCH_Y_PIN, INPUT_ANALOG);
    pinMode(POT_PIN, INPUT_ANALOG);

    calibrateJoystick();

    int initialPot =
        readAnalogAverage(POT_PIN, 16);

    filteredPot = (float)initialPot;
    lastPotValue = -1;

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

    scanJoystick();
    scanPotentiometer();

    if (midiDirty) {
        MidiUSB.flush();
        midiDirty = false;
    }

    digitalWrite(
        USB_LED_PIN,
        USB_Running() ? HIGH : LOW
    );

    delay(1);
}
