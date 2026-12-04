
#include <Arduino.h>
#include "USBAPI.h"
#include "PluggableUSB.h"
#include "MIDIUSB.h"

// =====================================
// PIN STM32F103C8T6
// =====================================
#define PITCH_X_PIN PB1   // VRx joystick
#define POT_PIN     PA5   // Potensiometer 10K
#define LED_PIN     PA7   // LED indikator

// PB0 (VRy) sengaja belum digunakan.

// =====================================
// PENGATURAN PITCH BEND
// =====================================
int pitchCenter = 2048;
int lastPitch = -1;
int lastVolume = -1;

const int DEADZONE = 80;
const int FILTER_SAMPLES = 12;
const int PITCH_CHANGE_THRESHOLD = 2;

// =====================================
// PEMBACAAN ADC DENGAN FILTER
// =====================================
int readADC(int pin) {
  long total = 0;

  for (int i = 0; i < FILTER_SAMPLES; i++) {
    total += analogRead(pin);
    delayMicroseconds(150);
  }

  return total / FILTER_SAMPLES;
}

// =====================================
// KALIBRASI TITIK TENGAH JOYSTICK X
// =====================================
void calibratePitch() {
  digitalWrite(LED_PIN, HIGH);

  // Biarkan tuas di posisi tengah
  delay(1500);

  long total = 0;

  for (int i = 0; i < 300; i++) {
    total += analogRead(PITCH_X_PIN);
    delay(3);
  }

  pitchCenter = total / 300;
  pitchCenter = constrain(pitchCenter, 200, 3895);

  digitalWrite(LED_PIN, LOW);
}

// =====================================
// KONVERSI ADC KE MIDI PITCH BEND
// =====================================
int calculatePitch(int value) {
  int difference = value - pitchCenter;

  // Zona netral untuk mencegah getaran kecil
  if (abs(difference) <= DEADZONE) {
    return 8192;
  }

  long result;

  if (difference > 0) {
    int range = 4095 - pitchCenter - DEADZONE;

    if (range < 1) range = 1;

    result = 8192L +
      ((long)(difference - DEADZONE) * 8191L) / range;
  } 
  else {
    int range = pitchCenter - DEADZONE;

    if (range < 1) range = 1;

    result = 8192L -
      ((long)(-difference - DEADZONE) * 8192L) / range;
  }

  return constrain(result, 0, 16383);
}

// =====================================
// KIRIM MIDI PITCH BEND
// =====================================
void sendPitch(int value) {
  midiEventPacket_t event = {
    0x0E,
    0xE0,
    (byte)(value & 0x7F),
    (byte)((value >> 7) & 0x7F)
  };

  MidiUSB.sendMIDI(event);
}

// =====================================
// KIRIM MIDI VOLUME CC7
// =====================================
void sendVolume(int value) {
  midiEventPacket_t event = {
    0x0B,
    0xB0,
    7,
    (byte)value
  };

  MidiUSB.sendMIDI(event);
}

// =====================================
// SETUP
// =====================================
void setup() {
  pinMode(LED_PIN, OUTPUT);

  analogReadResolution(12);

  MidiUSB.available();
  USB_Begin();

  while (!USB_Running()) {
    delay(5);
  }

  delay(500);

  // Kalibrasi X saat tuas berada di tengah
  calibratePitch();

  // Kirim nilai netral saat mulai
  sendPitch(8192);
  MidiUSB.flush();

  lastPitch = 8192;
}

// =====================================
// LOOP
// =====================================
void loop() {
  bool midiChanged = false;

  // ---------------------------------
  // PITCH BEND X - PB1
  // ---------------------------------
  int pitchRaw = readADC(PITCH_X_PIN);
  int pitchValue = calculatePitch(pitchRaw);

  if (abs(pitchValue - lastPitch) >= PITCH_CHANGE_THRESHOLD) {
    sendPitch(pitchValue);
    lastPitch = pitchValue;
    midiChanged = true;
  }

  // ---------------------------------
  // POTENSIOMETER - PA5 - CC7
  // ---------------------------------
  int potRaw = readADC(POT_PIN);

  int volume = map(potRaw, 0, 4095, 0, 127);
  volume = constrain(volume, 0, 127);

  if (volume != lastVolume) {
    sendVolume(volume);
    lastVolume = volume;
    midiChanged = true;
  }

  if (midiChanged) {
    MidiUSB.flush();
  }

  // ---------------------------------
  // BACA MIDI MASUK
  // ---------------------------------
  midiEventPacket_t rx;

  do {
    rx = MidiUSB.read();
  } while (rx.header != 0);

  delay(5);
}
