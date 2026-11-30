# MIDI MAPPING

## Keyboard

- Jumlah tuts: 61
- Matriks: 8 baris x 8 kolom
- Posisi yang digunakan: 61
- Tiga posisi terakhir tidak digunakan.
- MIDI channel: 1 (channel 0 pada kode).

Nomor nada pertama masih menunggu konfirmasi.

## Tombol panel

Matriks panel: 8 x 8.

Pemetaan sementara:

- Tombol 1  = CC 20
- Tombol 2  = CC 21
- ...
- Tombol 64 = CC 83

Saat ditekan: nilai CC 127.
Saat dilepas: nilai CC 0.

## Pitch-bend

Sumber: joystick X pada PB1.

Format: MIDI Pitch Bend 14-bit.

## LED USB

PA7 menyala ketika USB_Running()
menyatakan koneksi USB sudah berjalan.

LED ini bukan bukti bahwa aplikasi ORG
sedang menerima pesan MIDI.
