#include <Arduino.h>
#include "USBAPI.h"
#include "PluggableUSB.h"
#include "MIDIUSB.h"
#include <math.h>

// =================================
// ANGELET XTS690 - TEST FIRMWARE
// PITCH BEND + POTENTIOMETER ONLY
// STM32F103C8T6
// =================================

#define PITCH_PIN PB1
#define POT_PIN PA5
#define LED_PIN PA7

#define MIDI_CHANNEL 0

const uint8_t PITCH_CC_UNUSED = 0;
const uint8_t VOLUME_CC = 7;

uint16_t centerX = 2048;
float filteredX = 0;
float filteredPot = 0;

int lastPitch = -1;
int lastVolume = -1;

bool midiDirty = false;

int readAverage(uint32_t pin) {
    uint32_t total = 0;
    for (int i = 0; i < 16; i++) {
        total += analogRead(pin);
    }
    return total / 16;
}

void sendPitch(uint16_t value) {
    midiEventPacket_t p = {
        0x0E,
        0xE0,
        (uint8_t)(value & 127),
        (uint8_t)((value >> 7) & 127)
    };
    MidiUSB.sendMIDI(p);
    midiDirty = true;
}

void sendCC(uint8_t cc, uint8_t value) {
    midiEventPacket_t p = {
        0x0B,
        0xB0,
        cc,
        value
    };
    MidiUSB.sendMIDI(p);
    midiDirty = true;
}

void calibratePitch() {
    uint32_t total = 0;

    delay(1500);

    for (int i = 0; i < 200; i++) {
        total += analogRead(PITCH_PIN);
        delay(3);
    }

    centerX = total / 200;
    filteredX = centerX;
}

void setup() {
    pinMode(LED_PIN, OUTPUT);
    digitalWrite(LED_PIN, LOW);

    MidiUSB.available();
    USB_Begin();

    while (!USB_Running()) {
        delay(5);
    }

    analogReadResolution(12);

    pinMode(PITCH_PIN, INPUT_ANALOG);
    pinMode(POT_PIN, INPUT_ANALOG);

    calibratePitch();

    filteredPot = readAverage(POT_PIN);

    sendPitch(8192);
    sendCC(VOLUME_CC, 0);
    MidiUSB.flush();

    digitalWrite(LED_PIN, HIGH);
}

void loop() {
    midiEventPacket_t packet;

    do {
        packet = MidiUSB.read();
    } while (packet.header != 0);

    // PITCH BEND
    int rawX = readAverage(PITCH_PIN);

    filteredX +=
        ((float)rawX - filteredX) * 0.25f;

    float difference = filteredX - centerX;

    float axis;

    if (difference < 0) {
        axis = difference / (float)centerX;
    } else {
        axis = difference / (4095.0f - centerX);
    }

    if (axis > 1.0f) axis = 1.0f;
    if (axis < -1.0f) axis = -1.0f;

    if (fabsf(axis) < 0.04f) {
        axis = 0;
    } else {
        if (axis > 0)
            axis = (axis - 0.04f) / 0.96f;
        else
            axis = (axis + 0.04f) / 0.96f;
    }

    int pitch = 8192;

    if (axis >= 0)
        pitch += axis * 8191;
    else
        pitch += axis * 8192;

    pitch = constrain(pitch, 0, 16383);

    if (lastPitch < 0 ||
        abs(pitch - lastPitch) >= 2) {
        sendPitch(pitch);
        lastPitch = pitch;
    }

    // POTENTIOMETER PA5 -> CC7

    int rawPot = readAverage(POT_PIN);

    filteredPot +=
        ((float)rawPot - filteredPot) * 0.25f;

    int volume = constrain(
        (int)(filteredPot * 127.0f / 4095.0f),
        0, 127
    );

    if (lastVolume < 0 ||
        abs(volume - lastVolume) >= 1) {
        sendCC(VOLUME_CC, volume);
        lastVolume = volume;
    }

    if (midiDirty) {
        MidiUSB.flush();
        midiDirty = false;
    }

    digitalWrite(LED_PIN,
        USB_Running() ? HIGH : LOW);

    delay(2);
}
