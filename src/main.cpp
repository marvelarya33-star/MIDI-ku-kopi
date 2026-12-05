
#include <Arduino.h>
#include "USBAPI.h"
#include "PluggableUSB.h"
#include "MIDIUSB.h"
#include <stm32f1xx.h>

// ==================================================
// MIDI-ku-Kopi
// Angelet XTS690 - STM32F103C8T6
// USB MIDI + 61 KEY + PANEL + PITCH BEND + VOLUME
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

// JOYSTICK X
const uint32_t PITCH_X_PIN = PB1;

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

// PITCH BEND SETTINGS
const int PITCH_MIN = 0;
const int PITCH_CENTER = 8192;
const int PITCH_MAX = 16383;
const int PITCH_DEADZONE_ADC = 12;
const int PITCH_CHANGE_THRESHOLD = 4;

// ==================================================
// STATUS
// ==================================================

uint8_t keyDebounce[8][8] = {};
bool keyState[8][8] = {};

uint8_t panelDebounce[8][8] = {};
bool panelState[8][8] = {};
bool panelToggleState[8][8] = {};

int lastPitchBend = -1;
int lastPotValue = -1;

int pitchCenterADC = 2048;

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

// TRUE MIDI PITCH BEND 14-BIT
void sendPitchBend(int value) {

    value = constrain(value, PITCH_MIN, PITCH_MAX);

    uint8_t lsb = value & 0x7F;
    uint8_t msb = (value >> 7) & 0x7F;

    midiEventPacket_t packet = {
        0x0E,
        (uint8_t)(0xE0 | MIDI_CHANNEL),
        lsb,
        msb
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
        delayMicroseconds(200);
    }

    return (int)(total / samples);
}

// ==================================================
// PITCH CENTER CALIBRATION
// Joystick harus berada di posisi tengah saat dinyalakan
// ==================================================

void calibratePitchCenter() {

    uint32_t total = 0;

    for (uint8_t i = 0; i < 64; i++) {
        total += analogRead(PITCH_X_PIN);
        delay(2);
    }

    pitchCenterADC = total / 64;

    pitchCenterADC = constrain(
        pitchCenterADC,
        100,
        3995
    );
}

// ==================================================
// PITCH BEND - PB1
// TRUE MIDI PITCH BEND 14-BIT
// ==================================================

void scanPitchX() {

    int raw = readAnalogAverage(PITCH_X_PIN, 20);

    raw = constrain(raw, 0, 4095);

    int pitchValue;

    int difference = raw - pitchCenterADC;

    // CENTER DEADZONE
    if (abs(difference) <= PITCH_DEADZONE_ADC) {

        pitchValue = PITCH_CENTER;
    }

    // LEFT SIDE
    else if (difference < 0) {

        long value =
            (long)raw * PITCH_CENTER /
            pitchCenterADC;

        pitchValue = constrain(
            (int)value,
            PITCH_MIN,
            PITCH_CENTER
        );
    }

    // RIGHT SIDE
    else {

        int availableRange = 4095 - pitchCenterADC;

        if (availableRange < 1) {
            availableRange = 1;
        }

        long value =
            PITCH_CENTER +
            ((long)difference *
             (PITCH_MAX - PITCH_CENTER)) /
            availableRange;

        pitchValue = constrain(
            (int)value,
            PITCH_CENTER,
            PITCH_MAX
        );
    }

    if (lastPitchBend < 0 ||
        abs(pitchValue - lastPitchBend) >=
        PITCH_CHANGE_THRESHOLD) {

        sendPitchBend(pitchValue);

        lastPitchBend = pitchValue;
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

    normalized = constrain(
        normalized,
        0.0f,
        1.0f
    );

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

    // Joystick wajib diam di tengah saat proses ini
    calibratePitchCenter();

    int initialPot = readAnalogAverage(POT_PIN, 16);

    filteredPot = (float)initialPot;

    lastPotValue = -1;
    lastPitchBend = -1;

    // Kirim posisi tengah saat awal
    sendPitchBend(PITCH_CENTER);
    lastPitchBend = PITCH_CENTER;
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
