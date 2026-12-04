#include <Arduino.h>
#include "USBAPI.h"
#include "PluggableUSB.h"
#include "MIDIUSB.h"

// PIN
constexpr uint8_t PITCH_X_PIN = PB1;
constexpr uint8_t POT_PIN     = PA5;
constexpr uint8_t LED_PIN     = PA7;

// PITCH BEND
constexpr int ADC_MAX      = 4095;
constexpr int DEADZONE     = 140;
constexpr int MIDI_CENTER  = 8192;

constexpr float FILTER_ALPHA = 0.22f; // Lebih responsif untuk pitch bend
constexpr int MIDI_STEP    = 6;     // Resolusi langkah kirim MIDI

int pitchCenter  = 2048;
int lastPitch    = -1;
int lastVolume   = -1;

float filteredPitchADC = 2048.0f;
float filteredVolADC   = 0.0f;

// Baca rata-rata cepat beberapa sampel ADC
int readAveragedADC(uint8_t pin, uint8_t samples = 6) {
  long total = 0;
  for (uint8_t i = 0; i < samples; i++) {
    total += analogRead(pin);
  }
  return static_cast<int>(total / samples);
}

// KALIBRASI TITIK TENGAH (MEDIAN)
void calibratePitch() {
  digitalWrite(LED_PIN, HIGH);
  delay(300);

  constexpr int COUNT = 101;
  int samples[COUNT];

  for (int i = 0; i < COUNT; i++) {
    samples[i] = analogRead(PITCH_X_PIN);
    delay(2);
  }

  // Insertion sort untuk mengambil nilai median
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
  filteredPitchADC = static_cast<float>(pitchCenter);

  digitalWrite(LED_PIN, LOW);
}

// MAPPING ADC KE PITCH BEND (0..16383, TENGAH = 8192)
int calculatePitch(int adc) {
  adc = constrain(adc, 0, ADC_MAX);

  int delta = adc - pitchCenter;
  int distance = abs(delta);

  if (distance <= DEADZONE) {
    return MIDI_CENTER;
  }

  if (delta > 0) {
    int range = ADC_MAX - pitchCenter - DEADZONE;
    if (range < 1) range = 1;

    long value = MIDI_CENTER + ((static_cast<long>(distance - DEADZONE) * 8191L) / range);
    return static_cast<int>(constrain(value, 8192L, 16383L));
  } else {
    int range = pitchCenter - DEADZONE;
    if (range < 1) range = 1;

    long value = MIDI_CENTER - ((static_cast<long>(distance - DEADZONE) * 8192L) / range);
    return static_cast<int>(constrain(value, 0L, 8192L));
  }
}

// KIRIM PITCH BEND USB MIDI (CHANNEL 1 -> 0xE0)
void sendPitch(int value) {
  value = constrain(value, 0, 16383);
  midiEventPacket_t event = {
    0x0E,
    0xE0,
    static_cast<byte>(value & 0x7F),
    static_cast<byte>((value >> 7) & 0x7F)
  };
  MidiUSB.sendMIDI(event);
}

// KIRIM VOLUME CC7 (CHANNEL 1 -> 0xB0)
void sendVolume(int value) {
  value = constrain(value, 0, 127);
  midiEventPacket_t event = {
    0x0B,
    0xB0,
    7,
    static_cast<byte>(value)
  };
  MidiUSB.sendMIDI(event);
}

void setup() {
  pinMode(LED_PIN, OUTPUT);
  pinMode(PITCH_X_PIN, INPUT_ANALOG);
  pinMode(POT_PIN, INPUT_ANALOG);

  analogReadResolution(12);

  MidiUSB.available();
  USB_Begin();

  while (!USB_Running()) {
    delay(5);
  }

  delay(300);
  calibratePitch();

  // Kirim posisi netral pitch & nilai awal volume
  sendPitch(MIDI_CENTER);
  lastPitch = MIDI_CENTER;

  int initVolRaw = readAveragedADC(POT_PIN, 8);
  filteredVolADC = static_cast<float>(initVolRaw);
  int initVolume = map(initVolRaw, 0, ADC_MAX, 0, 127);
  initVolume = constrain(initVolume, 0, 127);
  sendVolume(initVolume);
  lastVolume = initVolume;

  MidiUSB.flush();
}

void loop() {
  bool changed = false;

  // 1. PITCH BEND (PB1)
  int rawPitch = readAveragedADC(PITCH_X_PIN, 6);
  filteredPitchADC = (FILTER_ALPHA * static_cast<float>(rawPitch)) +
                     ((1.0f - FILTER_ALPHA) * filteredPitchADC);

  int pitch = calculatePitch(static_cast<int>(filteredPitchADC + 0.5f));

  bool returnedToCenter = (pitch == MIDI_CENTER && lastPitch != MIDI_CENTER);
  if (returnedToCenter || abs(pitch - lastPitch) >= MIDI_STEP) {
    sendPitch(pitch);
    lastPitch = pitch;
    changed = true;
  }

  // 2. VOLUME CC7 (PA5)
  int rawVol = readAveragedADC(POT_PIN, 6);
  filteredVolADC = (0.20f * static_cast<float>(rawVol)) +
                   (0.80f * filteredVolADC);

  int volume = map(static_cast<int>(filteredVolADC + 0.5f), 0, ADC_MAX, 0, 127);
  volume = constrain(volume, 0, 127);

  if (volume != lastVolume) {
    sendVolume(volume);
    lastVolume = volume;
    changed = true;
  }

  if (changed) {
    MidiUSB.flush();
  }

  // Kosongkan buffer masuk USB MIDI agar tidak penuh
  midiEventPacket_t rx;
  do {
    rx = MidiUSB.read();
  } while (rx.header != 0);

  delay(2);
}
