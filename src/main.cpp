
#include <Arduino.h>
#include "USBAPI.h"
#include "PluggableUSB.h"
#include "MIDIUSB.h"
#include <stm32f1xx.h>
#include <math.h>

// ==================================================
// MIDI-ku-Kopi
// Angelet XTS690 - STM32F103C8T6
// 61 KEY + PANEL + USB LED + DUAL AXIS JOYSTICK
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

const uint32_t PITCH_X_PIN = PB1;  // HIJAU
const uint32_t PITCH_Y_PIN = PB0;  // KUNING

// ---------------- MIDI ----------------------------

const uint8_t MIDI_CHANNEL = 0;
const uint8_t VELOCITY = 100;

const uint8_t FIRST_KEY_NOTE = 36;
const uint8_t FIRST_PANEL_CC = 20;

const uint8_t DEBOUNCE_LIMIT = 5;

// ---------------- PITCH BEND ----------------------

const int PITCH_CENTER = 8192;

const float X_DEADZONE = 0.07f;
const float Y_DEADZONE = 0.08f;

const float FILTER_AMOUNT = 0.18f;

const float X_DIRECTION = 1.0f;
const float Y_DIRECTION = -1.0f;

// ---------------- MODULATION ----------------------

const uint8_t MODULATION_CC = 1;
const uint8_t SUSTAIN_CC = 64;

const float SUSTAIN_ON_LEVEL = 0.35f;
const float SUSTAIN_OFF_LEVEL = 0.22f;

// ---------------- STATUS --------------------------

uint8_t keyDebounce[8][8] = {};
bool keyState[8][8] = {};

uint8_t panelDebounce[8][8] = {};
bool panelState[8][8] = {};

uint16_t centerX = 2048;
uint16_t centerY = 2048;

float filteredX = 0.0f;
float filteredY = 0.0f;

int lastPitchValue = -1;
int lastModValue = -1;
int lastSustainState = -1;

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

// ==================================================
// MATRIX SETUP
// ==================================================

void setupMatrix() {

    RCC->APB2ENR |= RCC_APB2ENR_AFIOEN;

    // Nonaktifkan JTAG, pertahankan SWD.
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

// ==================================================
// PANEL BUTTON SCAN
// Satu tekanan stabil = satu perintah MIDI.
// Tidak mengirim CC saat tombol dilepas.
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

                    uint8_t buttonIndex = (r * 8) + c;

                    uint8_t cc =
                        FIRST_PANEL_CC + buttonIndex;

                    if (pressed) {
                        sendControlChange(cc, 127);
                    }
                }
            }
        }

        pinMode(rowPins[r], INPUT_PULLUP);
    }
}

// ==================================================
// JOYSTICK CALIBRATION
// ==================================================

void calibrateJoystick() {

    uint32_t totalX = 0;
    uint32_t totalY = 0;

    // Tuas joystick harus berada di posisi tengah.
    delay(500);

    for (uint16_t i = 0; i < 128; i++) {

        totalX += analogRead(PITCH_X_PIN);
        totalY += analogRead(PITCH_Y_PIN);

        delay(3);
    }

    centerX = totalX / 128;
    centerY = totalY / 128;

    filteredX = 0.0f;
    filteredY = 0.0f;

    lastPitchValue = -1;
    lastModValue = -1;
    lastSustainState = -1;
}

// ==================================================
// NORMALIZE ANALOG AXIS
// ==================================================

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

// ==================================================
// DEADZONE PROCESSING
// ==================================================

float applyDeadzone(float value, float deadzone) {

    if (fabsf(value) <= deadzone) {
        return 0.0f;
    }

    if (value > 0.0f) {
        return (value - deadzone) / (1.0f - deadzone);
    }

    return (value + deadzone) / (1.0f - deadzone);
}

// ==================================================
// DUAL AXIS JOYSTICK SCAN
// X = PITCH BEND
// Y = MODULATION DAN SUSTAIN
// ==================================================

void scanJoystick() {

    int rawX = analogRead(PITCH_X_PIN);
    int rawY = analogRead(PITCH_Y_PIN);

    float x =
        normalizeAxis(rawX, centerX) * X_DIRECTION;

    float y =
        normalizeAxis(rawY, centerY) * Y_DIRECTION;

    // Filter kedua sumbu secara terpisah.
    filteredX +=
        (x - filteredX) * FILTER_AMOUNT;

    filteredY +=
        (y - filteredY) * FILTER_AMOUNT;

    float pitchAxis =
        applyDeadzone(filteredX, X_DEADZONE);

    float modulationAxis =
        applyDeadzone(filteredY, Y_DEADZONE);

    // ----------------------------------------------
    // X AXIS = MIDI PITCH BEND
    // ----------------------------------------------

    int pitchValue =
        PITCH_CENTER +
        (int)(pitchAxis * 8191.0f);

    pitchValue = constrain(pitchValue, 0, 16383);

    if (lastPitchValue < 0 ||
        abs(pitchValue - lastPitchValue) >= 4) {

        sendPitchBend((uint16_t)pitchValue);

        lastPitchValue = pitchValue;
    }

    // ----------------------------------------------
    // Y AXIS UP = MIDI MODULATION CC 1
    // ----------------------------------------------

    int modValue = 0;

    if (modulationAxis > 0.0f) {

        modValue =
            (int)(modulationAxis * 127.0f);
    }

    modValue = constrain(modValue, 0, 127);

    if (lastModValue < 0 ||
        abs(modValue - lastModValue) >= 1) {

        sendControlChange(
            MODULATION_CC,
            (uint8_t)modValue
        );

        lastModValue = modValue;
    }

    // ----------------------------------------------
    // Y AXIS DOWN = SUSTAIN CC 64
    // ----------------------------------------------

    int sustainState =
        (lastSustainState < 0) ? 0 : lastSustainState;

    if (modulationAxis < -SUSTAIN_ON_LEVEL) {

        sustainState = 1;

    } else if (modulationAxis > -SUSTAIN_OFF_LEVEL) {

        sustainState = 0;
    }

    if (lastSustainState != sustainState) {

        sendControlChange(
            SUSTAIN_CC,
            sustainState ? 127 : 0
        );

        lastSustainState = sustainState;
    }
}

// ==================================================
// MAIN SETUP
// USB MIDI STARTS FIRST
// ==================================================

void setup() {

    pinMode(USB_LED_PIN, OUTPUT);
    digitalWrite(USB_LED_PIN, LOW);

    // Mulai USB MIDI lebih dahulu.
    MidiUSB.available();

    USB_Begin();

    // Tunggu sampai USB MIDI aktif.
    while (!USB_Running()) {

        digitalWrite(USB_LED_PIN, LOW);

        delay(5);
    }

    // Setelah USB aktif, siapkan matrix.
    setupMatrix();

    // Siapkan ADC joystick.
    analogReadResolution(12);

    pinMode(PITCH_X_PIN, INPUT_ANALOG);
    pinMode(PITCH_Y_PIN, INPUT_ANALOG);

    // Kalibrasi joystick setelah USB aktif.
    // Pastikan tuas berada di posisi tengah.
    calibrateJoystick();

    digitalWrite(USB_LED_PIN, HIGH);
}

// ==================================================
// MAIN LOOP
// ==================================================

void loop() {

    // Baca paket MIDI masuk.
    midiEventPacket_t packet;

    do {
        packet = MidiUSB.read();

    } while (packet.header != 0);

    // Scan seluruh input keyboard.
    scanKeyboard();

    // Scan tombol panel.
    scanPanelButtons();

    // Scan joystick dua sumbu.
    scanJoystick();

    // Kirim seluruh paket MIDI.
    MidiUSB.flush();

    // LED mengikuti status USB.
    digitalWrite(
        USB_LED_PIN,
        USB_Running() ? HIGH : LOW
    );

    delay(1);
}
