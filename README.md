# OpenRGB Coolmoon USB ARGB Plugin

Native C++ Plugin untuk **OpenRGB 1.0+ (Windows x64 / Plugin API v5)** untuk mengontrol **Coolmoon USB ARGB Controller (`USBFAN` / `ROBOBLOQ`)**.

---

## ⚡ Fitur Utama

- **Auto-Read Hardware Config**: Otomatis mendeteksi port aktif dan jumlah LED langsung dari memori MCU controller saat startup atau rescan devices.
- **Full Per-LED Control**: Menggunakan protokol streaming beruntun `0x88` (`mubu_chai`), memungkinkan kontrol mandiri per-titik LED tanpa batasan 16-LED dan tanpa bentrok broadcast.
- **Fan Speed Control (PWM)**: Kontrol kecepatan kipas bawaan (0–100%) dengan preset (Silent, Normal, Turbo, Full Speed) di tab **Settings -> Coolmoon USB**.
- **Motherboard PWM Sync**: Mengalihkan kendali kipas ke sinyal header PWM motherboard (`CHA_FAN2` dsb.) via opcode `0x08` (mode 0 = motherboard passthrough).
- **GPU Temperature Sync**: Sinkronisasi kecepatan kipas otomatis mengikuti suhu GPU NVIDIA secara real-time via native `nvml.dll` tanpa software tambahan.
- **Persistent Autosave**: Semua pengaturan fan speed, motherboard sync, dan GPU sync tersimpan otomatis ke Windows Registry (`HKCU\Software\OpenRGB\CoolmoonPlugin`) dan otomatis di-restore saat OpenRGB startup.
- **Manual Zone Resize**: Mendukung penyesuaian jumlah LED manual (1–200 LED per zone) lewat dialog bawaan **"Edit Zone"** di OpenRGB.
- **High LED Count Support**: Teruji stabil pada konfigurasi multi-kipas dan strip panjang (Port 72 LED, Port 18 LED, dsb., total 134+ LED).

---

## 🛠️ Spesifikasi Hardware

| Properti | Nilai |
| :--- | :--- |
| **Vendor ID (VID)** | `0x1A86` |
| **Product ID (PID)** | `0xFE05` |
| **Usage Page** | `0xFF00` (Vendor-Defined) |
| **Usage** | `0x0001` |
| **Interface** | `0` (USB HID) |

> [!IMPORTANT]
> **Tutup software resmi MoonCenter** sebelum menjalankan OpenRGB agar tidak terjadi konflik akses eksklusif perangkat USB HID.

---

## 📥 Instalasi (Siap Pakai)

1. Pastikan OpenRGB versi **1.0+ (Windows 64-bit)** sudah terpasang.
2. Salin file `OpenRGBCoolmoonPlugin.dll` ke direktori plugin OpenRGB:
   ```text
   %APPDATA%\OpenRGB\plugins\OpenRGBCoolmoonPlugin.dll
   ```
3. Buka **OpenRGB** -> buka tab **Settings** -> **Plugins**.
4. Aktifkan centang **Coolmoon Custom Fan ARGB Plugin**.
5. Di tab **Devices**, pilih **Coolmoon USB ARGB Hub** dan atur warna sesuai selera.
6. Di tab **Settings** -> **Coolmoon USB**, atur kecepatan kipas dan mode sinkronisasi.

---

## 🌀 Kontrol Kecepatan Kipas (Fan Speed Control)

Plugin ini dilengkapi antarmuka kontrol kipas terintegrasi di tab **Settings** -> **Coolmoon USB**:

1. **Slider PWM (0% – 100%)**: Atur kecepatan putaran kipas secara presisi dan seketika (*real-time* via opcode `0xFB`).
2. **Tombol Preset Cepat**:
   - **Silent (30%)**: Hening untuk kondisi santai / *idle*.
   - **Normal (60%)**: Kecepatan standar untuk pemakaian harian.
   - **Turbo (85%)**: Aliran udara tinggi untuk sesi beban / *gaming*.
   - **Full Speed (100%)**: Putaran maksimal untuk pendinginan instan.
3. **Motherboard PWM Sync Checkbox**:
   - Mengalihkan kontrol kecepatan kipas ke sinyal kabel header PWM motherboard (opcode `0x08`, mode 0), melepaskan override software sehingga kurva kipas mengikuti kontrol BIOS.
4. **GPU Temperature Sync Checkbox**:
   - Membaca suhu GPU NVIDIA (RTX series/GTX series) tiap 2 detik via native `nvml.dll`.
   - Kurva termal cerdas:
     - Suhu $\le 40^\circ\text{C}$ $\to$ **30% PWM** (Silent).
     - Suhu $40^\circ\text{C} - 80^\circ\text{C}$ $\to$ Interpolasi linier **30% – 100% PWM**.
     - Suhu $\ge 80^\circ\text{C}$ $\to$ **100% PWM** (Full Speed).
   - Tampilan live real-time: `GPU Temperature Sync (Suhu GPU: XX°C -> PWM: YY%)`.

---

## 🔨 Kompilasi Mandiri (Build from Source)

### Kebutuhan:
- Visual Studio 2022 / MSVC x64
- Windows SDK 10.0+
- Qt 6.8+ (MSVC 2022 64-bit)
- CMake 3.16+

### Perintah Build PowerShell:
```powershell
# 1. Konfigurasi Environment MSVC & Qt
$env:PATH = "C:\msvc\unpack\VC\Tools\MSVC\14.44.35207\bin\Hostx64\x64;C:\msvc\unpack\Windows Kits\10\bin\10.0.26100.0\x64;C:\Qt\6.8.3\msvc2022_64\bin;C:\Program Files\CMake\bin;" + $env:PATH
$env:INCLUDE = "C:\msvc\unpack\VC\Tools\MSVC\14.44.35207\include;C:\msvc\unpack\Windows Kits\10\Include\10.0.26100.0\ucrt;C:\msvc\unpack\Windows Kits\10\Include\10.0.26100.0\um;C:\msvc\unpack\Windows Kits\10\Include\10.0.26100.0\shared"
$env:LIB = "C:\msvc\unpack\VC\Tools\MSVC\14.44.35207\lib\x64;C:\msvc\unpack\Windows Kits\10\Lib\10.0.26100.0\ucrt\x64;C:\msvc\unpack\Windows Kits\10\Lib\10.0.26100.0\um\x64;C:\Qt\6.8.3\msvc2022_64\lib"

# 2. Generate Build
cmake -B build -G "NMake Makefiles" -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="C:/Qt/6.8.3/msvc2022_64" -DCMAKE_POLICY_VERSION_MINIMUM=3.5

# 3. Build Plugin DLL
cmake --build build --config Release
```
Output DLL berada di `build/OpenRGBCoolmoonPlugin.dll`.

---

## 📖 Dokumentasi Teknis Lengkap

Spesifikasi protokol USB HID, analisis paket mentah, dan breakdown reverse engineering tersedia di [openrgb_coolmoon_usb_plugin_blueprint.md](openrgb_coolmoon_usb_plugin_blueprint.md).
