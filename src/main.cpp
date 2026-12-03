
#include <Arduino.h>
#include "USBAPI.h"
#include "PluggableUSB.h"
#include "MIDIUSB.h"
#include <stm32f1xx.h>
#include <math.h>

// ==================================================
// MIDI-ku-Kopi - Angelet XTS690 / STM32F103C8T6
// 61 KEY + PANEL + USB LED + JOYSTICK + POT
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

const uint32_t PITCH_X_PIN = PB1;  // HIJAU: kiri-kanan Pitch Bend
const uint32_t PITCH_Y_PIN = PB0;  // KUNING: atas Modulation, bawah Sustain

// ---------------- POTENTIOMETER -------------------

const uint32_t POT_PIN = PA5;      // Kaki tengah potensio
const uint8_t POT_CC = 16;

// Arah potensio dibalik berdasarkan gejala pengujian sebelumnya.
const bool POT_INVERT = true;

// ---------------- MIDI ----------------------------

const uint8_t MIDI_CHANNEL = 0;
const uint8_t VELOCITY = 100;

const uint8_t FIRST_KEY_NOTE = 36;
const uint8_t FIRST_PANEL_CC = 20;

const uint8_t DEBOUNCE_LIMIT = 5;

// ---------------- JOYSTICK SETTINGS ----------------

const float X_DEADZONE = 0.055f;
const float Y_DEADZONE = 0.12f;
const float FILTER_AMOUNT = 0.22f;

// KY-023:
// Kiri = nilai ADC X tinggi, kanan = nilai ADC X rendah.
// Atas = nilai ADC Y tinggi.
const float X_DIRECTION = -1.0f;
const float Y_DIRECTION = 1.0f;

const float SUSTAIN_ON_LEVEL = 0.55f;
const float SUSTAIN_OFF_LEVEL = 0.30f;

const uint8_t MODULATION_CC = 1;
const uint8_t SUSTAIN_CC = 64;

// ---------------- STATUS --------------------------

uint8_t keyDebounce[8][8] = {};
bool keyState[8][8] = {};

uint8_t panelDebounce[8][8] = {};
bool panelState[8][8] = {};

uint16_t centerX = 2048;
uint16_t centerY = 2048;

float filteredX = 0.0f;
float filteredY = 0.0f;
float filteredPot = 0.0f;

int lastPitchValue = -1;
int lastModValue = -1;
int lastSustainState = -1;
int lastPotValue = -1;

// Batas ADC potensio dipelajari dari gerakan fisik minimum-maksimum.
int potRawMin = 4095;
int potRawMax = 0;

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

            bool pressed = (digitalRead(keyColPins[c]) == LOW);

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
// PANEL BUTTON SCAN
// ==================================================

void scanPanelButtons() {
    for (uint8_t r = 0; r < 8; r++) {
        pinMode(rowPins[r], OUTPUT_OPEN_DRAIN);
        digitalWrite(rowPins[r], LOW);
        delayMicroseconds(100);

        for (uint8_t c = 0; c < 8; c++) {
            bool pressed = (digitalRead(panelColPins[c]) == LOW);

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
                    uint8_t cc = FIRST_PANEL_CC + buttonIndex;

                    if (pressed) sendControlChange(cc, 127);
                }
            }
        }

        pinMode(rowPins[r], INPUT_PULLUP);
    }
}

// ==================================================
// ANALOG HELPERS
// ==================================================

int readAnalogAverage(uint32_t pin, uint8_t samples = 4) {
    uint32_t total = 0;

    for (uint8_t i = 0; i < samples; i++) {
        total += analogRead(pin);
    }

    return (int)(total / samples);
}

// ==================================================
// JOYSTICK CALIBRATION
// ==================================================

void calibrateJoystick() {
    uint32_t totalX = 0;
    uint32_t totalY = 0;

    // Joystick harus berada di tengah saat keyboard dinyalakan.
    delay(700);

    for (uint16_t i = 0; i < 160; i++) {
        totalX += analogRead(PITCH_X_PIN);
        totalY += analogRead(PITCH_Y_PIN);
        delay(3);
    }

    centerX = totalX / 160;
    centerY = totalY / 160;

    filteredX = 0.0f;
    filteredY = 0.0f;

    lastPitchValue = -1;
    lastModValue = -1;
    lastSustainState = -1;
}

// Normalisasi masing-masing arah secara terpisah.
// Dengan demikian, kedua arah tetap dapat mencapai rentang penuh.

float normalizeAxis(int raw, int center) {
    int difference = raw - center;

    if (difference < 0) {
        if (center < 100) return 0.0f;

        float value = (float)difference / (float)center;

        if (value < -1.0f) value = -1.0f;

        return value;
    }

    int positiveRange = 4095 - center;

    if (positiveRange < 100) return 0.0f;

    float value = (float)difference / (float)positiveRange;

    if (value > 1.0f) value = 1.0f;

    return value;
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
// X: Pitch Bend
// Y ATAS: Modulation CC1
// Y BAWAH: Sustain CC64
// ==================================================

void scanJoystick() {
    int rawX = readAnalogAverage(PITCH_X_PIN);
    int rawY = readAnalogAverage(PITCH_Y_PIN);

    float x = normalizeAxis(rawX, centerX) * X_DIRECTION;
    float y = normalizeAxis(rawY, centerY) * Y_DIRECTION;

    filteredX += (x - filteredX) * FILTER_AMOUNT;
    filteredY += (y - filteredY) * FILTER_AMOUNT;

    float pitchAxis = applyDeadzone(filteredX, X_DEADZONE);
    float yAxis = applyDeadzone(filteredY, Y_DEADZONE);

    // -------- X AXIS: PITCH BEND ONLY --------

    int pitchValue;

    if (pitchAxis >= 0.0f) {
        pitchValue = 8192 + (int)(pitchAxis * 8191.0f);
    } else {
        pitchValue = 8192 + (int)(pitchAxis * 8192.0f);
    }

    pitchValue = constrain(pitchValue, 0, 16383);

    if (lastPitchValue < 0 ||
        abs(pitchValue - lastPitchValue) >= 2) {

        sendPitchBend((uint16_t)pitchValue);
        lastPitchValue = pitchValue;
    }

    // -------- Y AXIS UP: MODULATION CC1 --------

    int modValue = 0;

    if (yAxis > 0.0f) {
        modValue = (int)(yAxis * 127.0f);
    }

    modValue = constrain(modValue, 0, 127);

    if (lastModValue < 0 ||
        abs(modValue - lastModValue) >= 2) {

        sendControlChange(MODULATION_CC, (uint8_t)modValue);
        lastModValue = modValue;
    }

    // -------- Y AXIS DOWN: SUSTAIN CC64 --------

    float downAxis = (yAxis < 0.0f) ? -yAxis : 0.0f;

    int sustainState =
        (lastSustainState < 0) ? 0 : lastSustainState;

    if (downAxis >= SUSTAIN_ON_LEVEL) {
        sustainState = 1;
    } else if (downAxis <= SUSTAIN_OFF_LEVEL) {
        sustainState = 0;
    }

    if (lastSustainState != sustainState) {
        sendControlChange(SUSTAIN_CC, sustainState ? 127 : 0);
        lastSustainState = sustainState;
    }
}

// ==================================================
// POTENTIOMETER SCAN
// PA5 -> CC16
// Batas minimum dan maksimum dipelajari dari putaran.
// ==================================================

void scanPotentiometer() {
    int raw = readAnalogAverage(POT_PIN, 4);

    // Pelajari batas aktual dari putaran potensio.
    if (raw < potRawMin) {
        potRawMin = raw;
    }

    if (raw > potRawMax) {
        potRawMax = raw;
    }

    filteredPot += ((float)raw - filteredPot) * 0.25f;

    int potRange = potRawMax - potRawMin;

    // Abaikan pembacaan sampai rentang gerakan cukup besar.
    if (potRange < 80) return;

    float normalized =
        (filteredPot - (float)potRawMin) / (float)potRange;

    if (normalized < 0.0f) normalized = 0.0f;
    if (normalized > 1.0f) normalized = 1.0f;

    if (POT_INVERT) {
        normalized = 1.0f - normalized;
    }

    int potValue = (int)(normalized * 127.0f + 0.5f);
    potValue = constrain(potValue, 0, 127);

    if (lastPotValue < 0 ||
        abs(potValue - lastPotValue) >= 1) {

        sendControlChange(POT_CC, (uint8_t)potValue);
        lastPotValue = potValue;
    }
}

// ==================================================
// MAIN SETUP
// ==================================================

void setup() {
    pinMode(USB_LED_PIN, OUTPUT);
    digitalWrite(USB_LED_PIN, LOW);

    // Urutan USB tetap seperti firmware yang sebelumnya berhasil.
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

    // Inisialisasi pembacaan potensio.
    int initialPot = readAnalogAverage(POT_PIN, 16);

    filteredPot = (float)initialPot;
    potRawMin = initialPot;
    potRawMax = initialPot;

    // LED menyala setelah USB MIDI aktif.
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

    MidiUSB.flush();

    digitalWrite(
        USB_LED_PIN,
        USB_Running() ? HIGH : LOW
    );

    delay(1);
}
