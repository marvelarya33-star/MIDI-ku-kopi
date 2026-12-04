
#include <Arduino.h>
#include "USBAPI.h"
#include "PluggableUSB.h"
#include "MIDIUSB.h"

// PIN STM32F103C8T6
#define PITCH_PIN PB1
#define POT_PIN   PA5
#define LED_PIN   PA7

int pitchCenter = 2048;
int lastPitch = -1;
int lastVolume = -1;

const int DEADZONE = 100;
const int FILTER_SAMPLES = 8;

// Membaca ADC dengan filter
int readADC(int pin) {
  long total = 0;

  for (int i = 0; i < FILTER_SAMPLES; i++) {
    total += analogRead(pin);
    delayMicroseconds(150);
  }

  return total / FILTER_SAMPLES;
}

// Kalibrasi posisi tengah pitch bend
void calibratePitch() {
  digitalWrite(LED_PIN, HIGH);
  delay(1200);

  long total = 0;

  for (int i = 0; i < 300; i++) {
    total += analogRead(PITCH_PIN);
    delay(3);
  }

  pitchCenter = total / 300;
  pitchCenter = constrain(pitchCenter, 200, 3895);

  digitalWrite(LED_PIN, LOW);
}

// Mengubah ADC menjadi nilai Pitch Bend 14-bit
int calculatePitch(int value) {
  int difference = value - pitchCenter;

  if (abs(difference) <= DEADZONE) {
    return 8192;
  }

  long result;

  if (difference > 0) {
    int range = 4095 - pitchCenter - DEADZONE;
    if (range < 1) range = 1;

    result = 8192L +
      ((long)(difference - DEADZONE) * 8191L) / range;
  } else {
    int range = pitchCenter - DEADZONE;
    if (range < 1) range = 1;

    result = 8192L -
      ((long)(-difference - DEADZONE) * 8192L) / range;
  }

  return constrain(result, 0, 16383);
}

// Mengirim MIDI Pitch Bend
void sendPitch(int value) {
  midiEventPacket_t event = {
    0x0E,
    0xE0,
    (byte)(value & 0x7F),
    (byte)((value >> 7) & 0x7F)
  };

  MidiUSB.sendMIDI(event);
}

// Mengirim MIDI CC Volume
void sendVolume(int value) {
  midiEventPacket_t event = {
    0x0B,
    0xB0,
    7,
    (byte)value
  };

  MidiUSB.sendMIDI(event);
}

void setup() {
  pinMode(LED_PIN, OUTPUT);

  analogReadResolution(12);

  MidiUSB.available();
  USB_Begin();

  while (!USB_Running()) {
    delay(5);
  }

  delay(500);
  calibratePitch();

  sendPitch(8192);
  MidiUSB.flush();
}

void loop() {
  bool midiChanged = false;

  // PITCH BEND
  int pitchValue = readADC(PITCH_PIN);
  int pitch = calculatePitch(pitchValue);

  if (lastPitch < 0 || abs(pitch - lastPitch) > 12) {
    sendPitch(pitch);
    lastPitch = pitch;
    midiChanged = true;
  }

  // POTENSIO 10K - CC7 VOLUME
  int potValue = readADC(POT_PIN);
  int volume = map(potValue, 0, 4095, 0, 127);
  volume = constrain(volume, 0, 127);

  if (volume != lastVolume) {
    sendVolume(volume);
    lastVolume = volume;
    midiChanged = true;
  }

  if (midiChanged) {
    MidiUSB.flush();
  }

  // Membaca MIDI masuk
  midiEventPacket_t rx;

  do {
    rx = MidiUSB.read();
  } while (rx.header != 0);

  delay(5);
}
