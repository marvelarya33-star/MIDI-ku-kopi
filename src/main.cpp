
#include <Arduino.h>
#include "USBAPI.h"
#include "PluggableUSB.h"
#include "MIDIUSB.h"
#include <stm32f1xx.h>

// =============================================
// PIN MATRIX ANGELET XTS690
// =============================================

const uint32_t rowPins[8] = {
  PC13, PC14, PC15, PA0,
  PA1, PA2, PA3, PA4
};

const uint32_t keyCols[8] = {
  PA15, PB3, PB4, PB5,
  PB6, PB7, PB8, PB9
};

const uint32_t panelCols[8] = {
  PB12, PB13, PB14, PB15,
  PA8, PA9, PA10, PB11
};

// =============================================
// PIN TAMBAHAN
// =============================================

const uint32_t LED_USB = PA7;
const uint32_t PITCH_PIN = PB1;

// =============================================
// MIDI
// =============================================

const uint8_t MIDI_CHANNEL = 0;
const uint8_t VELOCITY = 100;
const uint8_t DEBOUNCE_LIMIT = 5;

const uint8_t FIRST_PANEL_CC = 20;

// Nada C1 sampai C6 = MIDI note 24 sampai 84
const uint8_t keyNotes[61] = {
  24,25,26,27,28,29,30,31,
  32,33,34,35,
  36,37,38,39,40,41,42,43,
  44,45,47-0,47,
  48,49,50,51,52,53,54,55,
  56,57,58,59,
  60,61,62,63,64,65,66,67,
  68,69,70,71,
  72,73,74,75,76,77,78,79,
  80,81,82,83,84
};

// =============================================
// STATUS MATRIX DAN DEBOUNCE
// =============================================

bool keyState[8][8] = {};
bool keyCandidate[8][8] = {};
uint8_t keyCount[8][8] = {};

bool panelState[8][8] = {};
bool panelCandidate[8][8] = {};
uint8_t panelCount[8][8] = {};

// =============================================
// PITCH BEND
// =============================================

int lastPitchValue = -1;
const uint16_t PITCH_DEADBAND = 80;

// =============================================
// KIRIM MIDI
// =============================================

void sendMidi(uint8_t header, uint8_t status,
              uint8_t data1, uint8_t data2) {

  midiEventPacket_t packet = {
    header, status, data1, data2
  };

  MidiUSB.sendMIDI(packet);
  MidiUSB.flush();
}

void sendNoteOn(uint8_t note) {
  sendMidi(0x09, 0x90 | MIDI_CHANNEL,
           note, VELOCITY);
}

void sendNoteOff(uint8_t note) {
  sendMidi(0x08, 0x80 | MIDI_CHANNEL,
           note, 0);
}

void sendCC(uint8_t cc, uint8_t value) {
  sendMidi(0x0B, 0xB0 | MIDI_CHANNEL,
           cc, value);
}

void sendPitch(uint16_t value) {
  value = constrain(value, 0, 16383);

  sendMidi(
    0x0E,
    0xE0 | MIDI_CHANNEL,
    value & 0x7F,
    (value >> 7) & 0x7F
  );
}

// =============================================
// DEBOUNCE MATRIX
// =============================================

bool updateDebounce(
  bool reading,
  bool &state,
  bool &candidate,
  uint8_t &count
) {

  if (reading != candidate) {
    candidate = reading;
    count = 0;
    return false;
  }

  if (count < DEBOUNCE_LIMIT) {
    count++;
  }

  if (count >= DEBOUNCE_LIMIT &&
      state != candidate) {

    state = candidate;
    return true;
  }

  return false;
}

// =============================================
// SETUP MATRIX
// =============================================

void setupMatrix() {

  // Nonaktifkan JTAG, pertahankan SWD.
  // PA15, PB3, PB4 digunakan oleh matriks.
  RCC->APB2ENR |= RCC_APB2ENR_AFIOEN;

  AFIO->MAPR =
    (AFIO->MAPR & ~(0x7UL << 24)) |
    (0x2UL << 24);

  for (uint8_t r = 0; r < 8; r++) {
    pinMode(rowPins[r], INPUT_PULLUP);
  }

  for (uint8_t c = 0; c < 8; c++) {
    pinMode(keyCols[c], INPUT_PULLUP);
    pinMode(panelCols[c], INPUT_PULLUP);
  }
}

// =============================================
// SCAN KEYBOARD DAN PANEL
// =============================================

void scanMatrix() {

  for (uint8_t r = 0; r < 8; r++) {

    pinMode(rowPins[r], OUTPUT_OPEN_DRAIN);
    digitalWrite(rowPins[r], LOW);

    delayMicroseconds(100);

    // Baca 8 kolom keyboard
    for (uint8_t c = 0; c < 8; c++) {

      uint8_t index = r * 8 + c;

      if (index >= 61) continue;

      bool reading = (digitalRead(keyCols[c]) == LOW);

      if (updateDebounce(
        reading,
        keyState[r][c],
        keyCandidate[r][c],
        keyCount[r][c]
      )) {

        if (keyState[r][c]) {
          sendNoteOn(keyNotes[index]);
        } else {
          sendNoteOff(keyNotes[index]);
        }
      }
    }

    // Baca 8 kolom tombol panel
    for (uint8_t c = 0; c < 8; c++) {

      bool reading = (digitalRead(panelCols[c]) == LOW);

      if (updateDebounce(
        reading,
        panelState[r][c],
        panelCandidate[r][c],
        panelCount[r][c]
      )) {

        uint8_t cc = FIRST_PANEL_CC + (r * 8) + c;

        sendCC(cc, panelState[r][c] ? 127 : 0);
      }
    }

    pinMode(rowPins[r], INPUT_PULLUP);
  }
}

// =============================================
// PITCH BEND JOYSTICK PB1
// =============================================

void scanPitchBend() {

  int raw = analogRead(PITCH_PIN);

  uint16_t value = map(raw, 0, 4095, 0, 16383);

  if (lastPitchValue < 0 ||
      abs((int)value - lastPitchValue) > PITCH_DEADBAND) {

    sendPitch(value);
    lastPitchValue = value;
  }
}

// =============================================
// SETUP
// =============================================

void setup() {

  pinMode(LED_USB, OUTPUT);
  digitalWrite(LED_USB, LOW);

  pinMode(PITCH_PIN, INPUT_ANALOG);
  analogReadResolution(12);

  setupMatrix();

  MidiUSB.available();

  // Inisialisasi USB yang sudah digunakan
  // pada firmware sebelumnya
  USB_Begin();

  while (!USB_Running()) {
    digitalWrite(LED_USB, LOW);
    delay(5);
  }

  digitalWrite(LED_USB, HIGH);
}

// =============================================
// LOOP
// =============================================

void loop() {

  bool connected = USB_Running();

  digitalWrite(LED_USB, connected ? HIGH : LOW);

  if (!connected) {
    delay(5);
    return;
  }

  // Kosongkan paket MIDI masuk
  midiEventPacket_t packet;

  do {
    packet = MidiUSB.read();
  } while (packet.header != 0);

  scanMatrix();
  scanPitchBend();

  delay(1);
}
