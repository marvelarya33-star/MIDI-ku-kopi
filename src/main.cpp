
#include <Arduino.h>
#include <USBMIDI.h>

// PIN
#define PITCH_PIN PB1
#define POT_PIN   PA5
#define LED_PIN   PA7

USBMIDI MIDI;

int pitchCenter = 2048;
int lastPitch = -1;
int lastVolume = -1;

const int DEADZONE = 100;
const int FILTER_SAMPLES = 8;

int readADC(int pin) {
  long total = 0;

  for (int i = 0; i < FILTER_SAMPLES; i++) {
    total += analogRead(pin);
    delayMicroseconds(150);
  }

  return total / FILTER_SAMPLES;
}

void calibratePitch() {
  digitalWrite(LED_PIN, HIGH);
  delay(1200);

  long total = 0;

  for (int i = 0; i < 300; i++) {
    total += analogRead(PITCH_PIN);
    delay(3);
  }

  pitchCenter = total / 300;

  digitalWrite(LED_PIN, LOW);
}

int calculatePitch(int value) {
  int difference = value - pitchCenter;

  if (abs(difference) < DEADZONE) {
    return 8192;
  }

  long result;

  if (difference > 0) {
    result = 8192L +
      ((long)(difference - DEADZONE) * 8191L) /
      (4095 - pitchCenter - DEADZONE);
  } else {
    result = 8192L -
      ((long)(-difference - DEADZONE) * 8192L) /
      (pitchCenter - DEADZONE);
  }

  return constrain(result, 0, 16383);
}

void setup() {
  pinMode(LED_PIN, OUTPUT);

  analogReadResolution(12);

  MIDI.begin();

  delay(500);
  calibratePitch();
}

void loop() {
  // PITCH BEND
  int pitchValue = readADC(PITCH_PIN);
  int pitch = calculatePitch(pitchValue);

  if (abs(pitch - lastPitch) > 12) {
    MIDI.sendPitchBend(0, pitch);
    lastPitch = pitch;
  }

  // POTENSIO - CC7 VOLUME
  int potValue = readADC(POT_PIN);
  int volume = map(potValue, 0, 4095, 0, 127);
  volume = constrain(volume, 0, 127);

  if (volume != lastVolume) {
    MIDI.sendControlChange(7, volume, 0);
    lastVolume = volume;
  }

  MIDI.read();
  delay(5);
}
