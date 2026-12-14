# SnowMod

**Author: Damz**

## Build
GitHub Actions akan membangun library untuk `armeabi-v7a` dan `arm64-v8a` setiap ada push ke branch `main`. Hasilnya tersedia sebagai artifact `SnowMod-Damz` pada tab Actions.

## Instalasi
- GTA SA Android 2.10 64-bit: gunakan `arm64-v8a/libSnowMod.so`.
- Salin library ke folder AML mods sesuai struktur instalasi AML yang kamu gunakan.

## Konfigurasi
File `snow.ini` dibuat otomatis di:
`Android/data/com.rockstargames.gtasa/configs/`

Parameter yang tersedia: `count`, `size`, `fall`, `windx`, `windy`, `streak`, dan `box`.
Texture opsional `snow.tga` harus TGA 32-bit tanpa kompresi, dimensi pangkat dua, maksimal 256x256.

## Catatan pengujian
Ini baru efek partikel salju yang dirender di sekitar kamera. Belum ada sistem akumulasi salju pada permukaan jalan, bangunan, kendaraan, jejak ban, atau interaksi fisik dengan objek. Simbol dan offset struktur game masih harus diverifikasi pada build game target sebelum aman dipakai.
