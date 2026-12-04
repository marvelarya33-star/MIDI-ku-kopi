#include <Arduino.h>
#include "USBAPI.h"
#include "PluggableUSB.h"
#include "MIDIUSB.h"

// PIN
#define PITCH_X_PIN PB0
#define POT_PIN     PA5
#define LED_PIN     PA7

// PITCH BEND
constexpr int ADC_MAX = 4095;
constexpr int DEADZONE = 140;
constexpr int MIDI_CENTER = 8192;

constexpr float FILTER_ALPHA = 0.20f;
constexpr int MIDI_STEP = 6;

int pitchCenter = 2048;
int lastPitch = -1;
int lastVolume = -1;

float filteredADC = 2048.0f;

// ADC FILTER
int readADC(int pin) {
  long total = 0;

  for (int i = 0; i < 20; i++) {
    total += analogRead(pin);
    delayMicroseconds(200);
  }

  return total / 20;
}

// KALIBRASI NETRAL
void calibratePitch() {
  digitalWrite(LED_PIN, HIGH);

  delay(500);

  const int COUNT = 101;
  int samples[COUNT];

  for (int i = 0; i < COUNT; i++) {
    samples[i] = analogRead(PITCH_X_PIN);
    delay(3);
  }

  // Urutkan untuk mengambil median
  for (int i = 1; i < COUNT; i++) {
    int key = samples[i];
    int j = i - 1;

    while (j >= 0 && samples[j] > key) {
      samples[j + 1] = samples[j];
      j--;
    }

    samples[j + 1] = key;
  }

  pitchCenter = samples[COUNT / 2];

  filteredADC = pitchCenter;

  digitalWrite(LED_PIN, LOW);
}

// PITCH MAPPING
int calculatePitch(int adc) {
  adc = constrain(adc, 0, ADC_MAX);

  int delta = adc - pitchCenter;
  int distance = abs(delta);

  // Dead zone tepat di tengah
  if (distance <= DEADZONE) {
    return MIDI_CENTER;
  }

  if (delta > 0) {
    int range = ADC_MAX - pitchCenter - DEADZONE;
    if (range < 1) range = 1;

    long value = MIDI_CENTER +
      ((long)(distance - DEADZONE) * 8191L) / range;

    return constrain(value, 8192, 16383);
  }

  int range = pitchCenter - DEADZONE;
  if (range < 1) range = 1;

  long value = MIDI_CENTER -
    ((long)(distance - DEADZONE) * 8192L) / range;

  return constrain(value, 0, 8192);
}

// KIRIM PITCH BEND USB MIDI
void sendPitch(int value) {
  value = constrain(value, 0, 16383);
  midiEventPacket_t event = {
    0x0E,
    0xE0,
    (byte)(value & 0x7F),
    (byte)((value >> 7) & 0x7F)
  };

  MidiUSB.sendMIDI(event);
}

// KIRIM VOLUME CC7
void sendVolume(int value) {
  midiEventPacket_t event = {
    0x0B,
    0xB0,
    7,
    (byte)value
  };

  MidiUSB.sendMIDI(event);
}

// SETUP
void setup() {
  pinMode(LED_PIN, OUTPUT);
  pinMode(PITCH_X_PIN, INPUT_ANALOG);

  analogReadResolution(12);

  MidiUSB.available();
  USB_Begin();

  while (!USB_Running()) {
    delay(5);
  }

  delay(500);

  calibratePitch();

  sendPitch(MIDI_CENTER);
  MidiUSB.flush();

  lastPitch = MIDI_CENTER;
}

// LOOP
void loop() {
  bool changed = false;

  // PITCH X - PB0
  int raw = readADC(PITCH_X_PIN);

  filteredADC =
    FILTER_ALPHA * raw +
    (1.0f - FILTER_ALPHA) * filteredADC;

  int pitch = calculatePitch((int)(filteredADC + 0.5f));

  bool backToCenter = (pitch == MIDI_CENTER && lastPitch != MIDI_CENTER);
  if (backToCenter || abs(pitch - lastPitch) >= MIDI_STEP) {
    sendPitch(pitch);
    lastPitch = pitch;
    changed = true;
  }

  // VOLUME - PA5
  int potRaw = readADC(POT_PIN);

  int volume = map(potRaw, 0, 4095, 0, 127);
  volume = constrain(volume, 0, 127);

  if (volume != lastVolume) {
    sendVolume(volume);
    lastVolume = volume;
    changed = true;
  }

  if (changed) {
    MidiUSB.flush();
  }

  midiEventPacket_t rx;

  do {
    rx = MidiUSB.read();
  } while (rx.header != 0);

  delay(5);
}
