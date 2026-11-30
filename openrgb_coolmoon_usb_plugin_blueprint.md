# Blueprint & Spesifikasi Teknis: Native OpenRGB C++ Plugin untuk Coolmoon / USBFAN (`1A86:FE05`)

Dokumen ini berfungsi sebagai **Single Source of Truth (SSOT)** dan dokumentasi teknis lengkap untuk *Native OpenRGB C++ Plugin* (`.dll`) pada Windows x64 (**OpenRGB 1.0+ / Plugin API v5**).

---

## 1. Ringkasan Proyek & Target Hardware

* **Target Aplikasi:** OpenRGB 1.0+ (Windows 64-bit, Plugin API v5).
* **Target Hardware Controller:** Coolmoon USB ARGB Controller (terdeteksi di Windows sebagai `USBFAN` / `ROBOBLOQ`).
* **Identitas USB HID:**
  * **Vendor ID (`VID`):** `0x1A86`
  * **Product ID (`PID`):** `0xFE05`
  * **Usage Page:** Vendor-Defined (`0xFF00`), Usage: `0x0001`
  * **Interface Number:** `0`
* **Topologi Port & LED Fisik (Hasil Deteksi MCU):**
  * Port 0 (Order 1): 8 LED
  * Port 1 (Order 2): 8 LED
  * Port 2 (Order 3): 10 LED
  * Port 3 (Order 4): 8 LED
  * Port 4 (Order 5): 10 LED
  * Port 5..7: 0 LED (tidak terhubung / kosong)
  * Port 8 (Order 9): 72 LED (daisy-chain fan/strip)
  * Port 9 (Order 10): 18 LED (strip)
  * **Total Rantai LED Aktif:** **134 LED**
* **Fitur Utama Plugin:**
  1. **Auto-Read Hardware Config:** Otomatis membaca jumlah LED & status port dari EEPROM/MCU controller saat startup atau rescan devices.
  2. **Full Per-LED Control:** Menggunakan protokol continuous stream `0x88` (`mubu_chai`), memungkinkan kontrol mandiri per-titik LED tanpa batasan 16 LED.
  3. **Manual Zone Resize:** Tombol **Edit Zone** aktif di UI OpenRGB (`ZONE_FLAG_MANUALLY_CONFIGURABLE_SIZE`), pengguna bebas mengatur jumlah LED (1–200 LED) tiap port secara manual.
  4. **Fan Speed Control (PWM):** Slider presisi (0–100%) dan tombol preset (Silent 30%, Normal 60%, Turbo 85%, Full Speed 100%) via opcode `0xFB`.
  5. **Motherboard PWM Sync:** Opsi passthrough sinyal header motherboard (`CHA_FAN`) via opcode `0x08` (`mode = 0`).
  6. **GPU Temperature Sync:** Sinkronisasi kecepatan kipas otomatis mengikuti suhu GPU NVIDIA secara real-time via native NVIDIA Management Library (`nvml.dll`).
  7. **Persistent Autosave:** Pengaturan otomatis tersimpan di Windows Registry (`HKCU\Software\OpenRGB\CoolmoonPlugin`) dan di-restore saat OpenRGB startup.

---

## 2. Spesifikasi Protokol USB HID

Controller Coolmoon berkomunikasi lewat **USB HID Report** ukuran tetap **64 byte** (di Windows ditambahkan 1 byte `Report ID = 0x00` di depan, total **65 byte**).

### 2.1. Protokol Utama: Continuous Streaming (`0x88` / `mubu_chai`)
Digunakan untuk pengiriman warna LED ke seluruh port dalam satu frame berkelanjutan. Mengatasi limit 16-LED dan bug broadcast pada protokol lama.

* **Format Paket (64 byte):**

| Offset Byte | Panjang | Nilai Hex | Keterangan |
| :--- | :--- | :--- | :--- |
| `0` | 1 Byte | `0x88` | Opcode Continuous RGB Stream |
| `1` | 1 Byte | `z` | Total paket/chunk (`ceil(total_byte / 60)`) |
| `2` | 1 Byte | `1..z` | Nomor urut chunk (1-based index) |
| `3 – 62` | s.d. 60 Byte | `R0 G0 B0 ...` | Payload warna LED mentah (maksimal 20 LED per paket) urutan **`R-G-B`** |
| `63` | 1 Byte | `SUM & 0xFF` | Checksum: `SUM(Byte 0..62) & 0xFF` |

Untuk 134 LED (402 byte payload), driver membagi payload menjadi **7 paket chunk** yang dikirim berurutan.

### 2.2. Protokol Auto-Read Konfigurasi MCU (`0x52 0x42 0x07`)
Digunakan oleh plugin saat inisialisasi untuk membaca konfigurasi port dan jumlah LED dari MCU.

* **Request Paket:**
  `[0x52, 0x42, 0x07, 0x00, 0x01, 0xFF, Checksum]` (panjang 64 byte, sisa diisi `0x00`).
* **Respon dari MCU (64 byte):**
  * `Byte 0..5`: Header `52 42 39 00 01 FF`
  * `Byte 6..55`: 10 record port (@ 5 byte per port untuk Port 0..9):
    * `Byte +0..+1`: Jumlah LED (`uint16_t` Little-Endian)
    * `Byte +2`: Tipe / Status Flag
    * `Byte +3`: Port ID (`0..9`)
    * `Byte +4`: Reserved / Padding (`0x00`)

### 2.3. Protokol Fan Speed PWM (`0xFB`)
Digunakan untuk mengatur kecepatan putaran kipas (PWM duty cycle 0% - 100%).
* **Format Paket (64 byte):**
  * `Byte 0`: `0x52` ('R')
  * `Byte 1`: `0x42` ('B')
  * `Byte 2`: `0x07` (Panjang paket aktif)
  * `Byte 3`: `0x00`
  * `Byte 4`: `0xFB` (Opcode Fan Speed PWM)
  * `Byte 5`: `speed_pct` (Nilai kecepatan `0` s/d `100`)
  * `Byte 6`: `SUM(Byte 0..5) & 0xFF` (Checksum)
  * `Byte 7..63`: Padding `0x00`

### 2.4. Protokol Mode Otoritas Kipas (`0x08`)
Digunakan untuk mengalihkan kendali kipas antara kontrol manual software dan sinyal PWM header motherboard.
* **Format Paket (64 byte):**
  * `Byte 0`: `0x52` ('R')
  * `Byte 1`: `0x42` ('B')
  * `Byte 2`: `0x07` (Panjang paket aktif)
  * `Byte 3`: `0x00`
  * `Byte 4`: `0x08` (Opcode Fan Control Authority)
  * `Byte 5`: `mode` (`0` = Motherboard PWM Sync, `1` = Manual/Software)
  * `Byte 6`: `SUM(Byte 0..5) & 0xFF` (Checksum)
  * `Byte 7..63`: Padding `0x00`

### 2.5. Arsitektur GPU Temperature Sync (NVIDIA NVML)
Digunakan untuk mengatur kecepatan kipas secara dinamis berdasarkan suhu GPU saat beban komputasi/gaming:
* **Mekanisme Sensor:** Membaca suhu GPU secara langsung melalui `nvml.dll` (`nvmlInit_v2`, `nvmlDeviceGetHandleByIndex_v2`, `nvmlDeviceGetTemperature`) tanpa library tambahan.
* **Interval Pembaruan:** `QTimer` berkala tiap **2000 ms** (2 detik) berjalan di background.
* **Kurva Termal Kipas:**
  * $\text{Suhu} \le 40^\circ\text{C} \implies \text{PWM} = 30\%$ (Silent).
  * $40^\circ\text{C} < \text{Suhu} < 80^\circ\text{C} \implies \text{PWM} = 30 + (\text{temp} - 40) \times \frac{70}{40}$ (Interpolasi linier).
  * $\text{Suhu} \ge 80^\circ\text{C} \implies \text{PWM} = 100\%$ (Full Speed).
* **Mutual Exclusion:**
  * Mengaktifkan GPU Sync otomatis menonaktifkan Motherboard Sync.
  * Mengaktifkan Motherboard Sync otomatis menghentikan timer GPU Sync.
  * Menonaktifkan keduanya mengembalikan kendali manual ke posisi slider/preset.

---

## 3. Struktur Direktori Proyek

```text
coolmoon-plugin-openrgb/
├── .gitignore                              <-- Abaikan build/, *.dll, dsb.
├── .gitmodules                             <-- Referensi submodule OpenRGB SDK
├── CMakeLists.txt                          <-- Script kompilasi CMake (Qt6 + hidapi + OpenRGB SDK)
├── OpenRGBCoolmoonPlugin.json              <-- Metadata plugin Qt (API Version 5)
├── OpenRGBCoolmoonPlugin.h                 <-- Entry-point OpenRGB Plugin API v5
├── OpenRGBCoolmoonPlugin.cpp               <-- Inisialisasi plugin, auto-read, & registrasi controller
├── RGBController_CoolmoonUSB.h             <-- Header controller virtual & deklarasi zone
├── RGBController_CoolmoonUSB.cpp           <-- Handler update LED, mode, & resize zone
├── CoolmoonUSBDriver.h                     <-- Driver HID USB, definisi struct port & RGB
├── CoolmoonUSBDriver.cpp                   <-- Implementasi pengiriman paket 0x88 & pembacaan config
├── openrgb_coolmoon_usb_plugin_blueprint.md<-- Dokumen spesifikasi teknis (SSOT)
└── third_party/
    └── OpenRGB/                            <-- Header OpenRGB SDK (CalcProgrammer1/OpenRGB)
```

---

## 4. Panduan Kompilasi & Deployment

### Persyaratan Lingkungan:
* **MSVC Hostx64 x64** (Visual Studio 2022 / Build Tools)
* **Windows SDK 10.0+**
* **Qt 6.8+ (msvc2022_64)**
* **CMake 3.16+**

### Perintah Build PowerShell:
```powershell
# 1. Konfigurasi Environment MSVC & Qt
$env:PATH = "C:\msvc\unpack\VC\Tools\MSVC\14.44.35207\bin\Hostx64\x64;C:\msvc\unpack\Windows Kits\10\bin\10.0.26100.0\x64;C:\Qt\6.8.3\msvc2022_64\bin;C:\Program Files\CMake\bin;" + $env:PATH
$env:INCLUDE = "C:\msvc\unpack\VC\Tools\MSVC\14.44.35207\include;C:\msvc\unpack\Windows Kits\10\Include\10.0.26100.0\ucrt;C:\msvc\unpack\Windows Kits\10\Include\10.0.26100.0\um;C:\msvc\unpack\Windows Kits\10\Include\10.0.26100.0\shared"
$env:LIB = "C:\msvc\unpack\VC\Tools\MSVC\14.44.35207\lib\x64;C:\msvc\unpack\Windows Kits\10\Lib\10.0.26100.0\ucrt\x64;C:\msvc\unpack\Windows Kits\10\Lib\10.0.26100.0\um\x64;C:\Qt\6.8.3\msvc2022_64\lib"

# 2. Generate Build Files
cmake -B build -G "NMake Makefiles" -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="C:/Qt/6.8.3/msvc2022_64" -DCMAKE_POLICY_VERSION_MINIMUM=3.5

# 3. Kompilasi DLL
cmake --build build --config Release

# 4. Deploy ke OpenRGB
$dst = "$env:APPDATA\OpenRGB\plugins\OpenRGBCoolmoonPlugin.dll"
$src = "build\OpenRGBCoolmoonPlugin.dll"
if (Test-Path $dst) { Move-Item $dst "$dst.old" -Force }
Copy-Item $src $dst -Force
```

---

## 5. Implementasi Kode Lengkap

### 5.1. `OpenRGBCoolmoonPlugin.json`
```json
{
    "OpenRGBPluginAPIVersion": 5,
    "Id": "coolmoon_custom_fan_plugin"
}
```

### 5.2. `CoolmoonUSBDriver.h`
```cpp
#pragma once

#include <cstdint>
#include <string>
#include <vector>
#include "hidapi.h"

#define COOLMOON_VID 0x1A86
#define COOLMOON_PID 0xFE05

struct RGBColorData {
    uint8_t r;
    uint8_t g;
    uint8_t b;
};

struct CoolmoonPort {
    uint8_t     channel;      // Port index (0..9)
    std::string name;         // Zone name
    unsigned    leds_max;     // Max LEDs for Edit Zone
    unsigned    leds_default; // Active LED count
};

class CoolmoonUSBDriver {
public:
    CoolmoonUSBDriver(hid_device* handle, std::string path);
    ~CoolmoonUSBDriver();

    std::string GetLocation() const { return device_path; }

    // Auto-read active ports and LED count from MCU
    std::vector<CoolmoonPort> ReadFanConfig();

    // Per-port, max 16 LED: protocol 0x52 0x42
    void SendChannelLEDs(uint8_t channel, const std::vector<RGBColorData>& leds);
    // Broadcast all ports, unlimited LED: protocol 0x88 (mubu_chai)
    void SendBroadcastLEDs(const std::vector<RGBColorData>& all_leds);
    void CommitFrame();

private:
    hid_device* dev;
    std::string device_path;
    void WritePacket64(const uint8_t payload[64]);
};
```

### 5.3. `CoolmoonUSBDriver.cpp`
```cpp
#include "CoolmoonUSBDriver.h"
#include <algorithm>
#include <cstring>

CoolmoonUSBDriver::CoolmoonUSBDriver(hid_device* handle, std::string path)
    : dev(handle), device_path(std::move(path)) {}

CoolmoonUSBDriver::~CoolmoonUSBDriver() {
    if (dev) {
        hid_close(dev);
        dev = nullptr;
    }
}

void CoolmoonUSBDriver::WritePacket64(const uint8_t payload[64]) {
    if (!dev) return;

    uint8_t report[65];
    report[0] = 0x00;
    std::memcpy(&report[1], payload, 64);
    hid_write(dev, report, sizeof(report));
}

std::vector<CoolmoonPort> CoolmoonUSBDriver::ReadFanConfig() {
    std::vector<CoolmoonPort> detected_ports;
    if (!dev) return detected_ports;

    uint8_t req[64] = {0};
    req[0] = 0x52; // 'R'
    req[1] = 0x42; // 'B'
    req[2] = 0x07;
    req[3] = 0x00;
    req[4] = 0x01;
    req[5] = 0xFF;
    uint32_t sum = 0;
    for (int i = 0; i < 6; ++i) {
        sum += req[i];
    }
    req[6] = static_cast<uint8_t>(sum & 0xFF);

    WritePacket64(req);

    uint8_t resp[64] = {0};
    int res = hid_read_timeout(dev, resp, sizeof(resp), 1500);
    if (res >= 56 && resp[0] == 0x52 && resp[1] == 0x42 && resp[4] == 0x01) {
        for (uint8_t p = 0; p < 10; ++p) {
            size_t offset = 6 + p * 5;
            uint16_t count = resp[offset] | (resp[offset + 1] << 8);
            uint8_t port_id = resp[offset + 3];

            if (count > 0) {
                CoolmoonPort port;
                port.channel = port_id;
                port.name = "Port " + std::to_string(port_id + 1) + " (" + std::to_string(count) + " LED)";
                port.leds_max = 200;
                port.leds_default = count;
                detected_ports.push_back(port);
            }
        }
    }

    return detected_ports;
}

void CoolmoonUSBDriver::SendChannelLEDs(uint8_t channel, const std::vector<RGBColorData>& leds) {
    const size_t max_leds_per_pkt = 16;
    const size_t total_leds = leds.size();
    uint8_t packet_idx = 0;

    for (size_t offset = 0; offset < total_leds; offset += max_leds_per_pkt) {
        uint8_t pkt[64] = {0};
        size_t chunk = std::min(max_leds_per_pkt, total_leds - offset);

        pkt[0]  = 0x52;
        pkt[1]  = 0x42;
        pkt[2]  = 0x3C;
        pkt[3]  = packet_idx;
        pkt[4]  = 0x03;
        pkt[5]  = (channel == 0xFF) ? 0xFF : 0xFD;
        pkt[6]  = channel;
        pkt[7]  = 0x00;
        pkt[8]  = 0x03;
        pkt[9]  = 0x01;
        pkt[10] = 0x99;

        for (size_t i = 0; i < chunk; ++i) {
            const auto& c = leds[offset + i];
            pkt[11 + (i * 3) + 0] = c.r;
            pkt[11 + (i * 3) + 1] = c.g;
            pkt[11 + (i * 3) + 2] = c.b;
        }

        uint8_t checksum = 0;
        for (int b = 0; b < 59; ++b) {
            checksum = static_cast<uint8_t>(checksum + pkt[b]);
        }
        pkt[59] = checksum;

        WritePacket64(pkt);
        packet_idx++;
    }
}

void CoolmoonUSBDriver::SendBroadcastLEDs(const std::vector<RGBColorData>& all_leds) {
    if (!dev || all_leds.empty()) return;

    std::vector<uint8_t> flat;
    flat.reserve(all_leds.size() * 3);
    for (const auto& c : all_leds) {
        flat.push_back(c.r);
        flat.push_back(c.g);
        flat.push_back(c.b);
    }

    const size_t total_bytes = flat.size();
    const uint8_t z = static_cast<uint8_t>((total_bytes + 59) / 60);

    for (uint8_t i = 0; i < z; ++i) {
        uint8_t pkt[64] = {0};
        pkt[0] = 0x88;
        pkt[1] = z;
        pkt[2] = i + 1;

        size_t start_idx = i * 60;
        size_t chunk_len = std::min(static_cast<size_t>(60), total_bytes - start_idx);
        for (size_t j = 0; j < chunk_len; ++j) {
            pkt[3 + j] = flat[start_idx + j];
        }

        uint32_t sum = 0;
        for (int b = 0; b < 63; ++b) {
            sum += pkt[b];
        }
        pkt[63] = static_cast<uint8_t>(sum & 0xFF);

        WritePacket64(pkt);
    }
}

void CoolmoonUSBDriver::CommitFrame() {
}
```

### 5.4. `RGBController_CoolmoonUSB.h`
```cpp
#pragma once

#include <memory>
#include <vector>
#include <string>
#include "RGBControllerInterface.h"
#include "CoolmoonUSBDriver.h"

class RGBController_CoolmoonUSB {
public:
    RGBController_CoolmoonUSB(std::shared_ptr<CoolmoonUSBDriver> drv,
                               std::vector<CoolmoonPort> ports);
    ~RGBController_CoolmoonUSB() = default;

    RGBController_Setup CreateSetup();
    void SetControllerInterface(RGBControllerInterface* iface) { controller = iface; }
    RGBControllerInterface* GetControllerInterface() const { return controller; }

    void DeviceUpdateLEDs();
    void DeviceUpdateZoneLEDs(int zone);
    void DeviceUpdateSingleLED(int led);
    void DeviceUpdateMode();
    void DeviceConfigureZone(int zone);

private:
    std::shared_ptr<CoolmoonUSBDriver> driver;
    std::vector<CoolmoonPort> ports;
    RGBControllerInterface* controller = nullptr;
};
```

### 5.5. `RGBController_CoolmoonUSB.cpp`
```cpp
#include "RGBController_CoolmoonUSB.h"
#include <algorithm>

static void StaticUpdateLEDs(void* obj)              { if (obj) static_cast<RGBController_CoolmoonUSB*>(obj)->DeviceUpdateLEDs(); }
static void StaticUpdateZoneLEDs(void* obj, int z)   { if (obj) static_cast<RGBController_CoolmoonUSB*>(obj)->DeviceUpdateZoneLEDs(z); }
static void StaticUpdateSingleLED(void* obj, int l)  { if (obj) static_cast<RGBController_CoolmoonUSB*>(obj)->DeviceUpdateSingleLED(l); }
static void StaticUpdateMode(void* obj)              { if (obj) static_cast<RGBController_CoolmoonUSB*>(obj)->DeviceUpdateMode(); }
static void StaticConfigureZone(void* obj, int z)    { if (obj) static_cast<RGBController_CoolmoonUSB*>(obj)->DeviceConfigureZone(z); }

RGBController_CoolmoonUSB::RGBController_CoolmoonUSB(
    std::shared_ptr<CoolmoonUSBDriver> drv,
    std::vector<CoolmoonPort> p)
    : driver(std::move(drv)), ports(std::move(p)) {}

RGBController_Setup RGBController_CoolmoonUSB::CreateSetup() {
    RGBController_Setup setup;
    setup.name        = "Coolmoon USB ARGB Hub";
    setup.vendor      = "Coolmoon / USBFAN";
    setup.type        = DEVICE_TYPE_LEDSTRIP;
    setup.description = "Coolmoon USB ARGB Hub - per-port independent control";
    setup.location    = driver->GetLocation();
    setup.serial      = "";
    setup.version     = "1.2.0";
    setup.flags       = 0;
    setup.active_mode = 0;

    mode Direct;
    Direct.name       = "Direct";
    Direct.value      = 0x03;
    Direct.flags      = MODE_FLAG_HAS_PER_LED_COLOR;
    Direct.color_mode = MODE_COLORS_PER_LED;
    setup.modes.push_back(Direct);

    for (size_t i = 0; i < ports.size(); ++i) {
        const auto& p = ports[i];

        zone z;
        z.name       = p.name;
        z.type       = ZONE_TYPE_LINEAR;
        z.flags      = ZONE_FLAG_MANUALLY_CONFIGURABLE_SIZE;
        z.leds_min   = 1;
        z.leds_max   = p.leds_max;
        z.leds_count = p.leds_default;
        setup.zones.push_back(z);

        for (unsigned j = 0; j < p.leds_default; ++j) {
            led l;
            l.name  = p.name + " LED " + std::to_string(j + 1);
            l.value = static_cast<unsigned>((i << 8) | j);
            setup.leds.push_back(l);
        }
    }

    setup.object_ptr            = this;
    setup.DeviceUpdateLEDs      = &StaticUpdateLEDs;
    setup.DeviceUpdateZoneLEDs  = &StaticUpdateZoneLEDs;
    setup.DeviceUpdateSingleLED = &StaticUpdateSingleLED;
    setup.DeviceUpdateMode      = &StaticUpdateMode;
    setup.DeviceConfigureZone   = &StaticConfigureZone;
    setup.DeviceSaveMode        = nullptr;
    setup.DeviceUpdateZoneMode                        = nullptr;
    setup.DeviceUpdateDeviceSpecificConfiguration     = nullptr;
    setup.DeviceUpdateDeviceSpecificZoneConfiguration = nullptr;

    return setup;
}

void RGBController_CoolmoonUSB::DeviceUpdateLEDs() {
    if (!controller) return;

    unsigned int total_leds = 0;
    for (size_t i = 0; i < ports.size(); ++i) {
        total_leds += controller->GetZoneLEDsCount(static_cast<unsigned int>(i));
    }

    std::vector<RGBColorData> buf(total_leds);
    for (unsigned int i = 0; i < total_leds; ++i) {
        RGBColor c = controller->GetColor(i);
        buf[i] = {
            static_cast<uint8_t>(RGBGetRValue(c)),
            static_cast<uint8_t>(RGBGetGValue(c)),
            static_cast<uint8_t>(RGBGetBValue(c))
        };
    }
    driver->SendBroadcastLEDs(buf);
}

void RGBController_CoolmoonUSB::DeviceUpdateZoneLEDs(int /*zone*/) {
    DeviceUpdateLEDs();
}

void RGBController_CoolmoonUSB::DeviceUpdateSingleLED(int /*led*/) {
    DeviceUpdateLEDs();
}

void RGBController_CoolmoonUSB::DeviceUpdateMode() {
    DeviceUpdateLEDs();
}

void RGBController_CoolmoonUSB::DeviceConfigureZone(int /*zone*/) {
    DeviceUpdateLEDs();
}
```

### 5.6. `OpenRGBCoolmoonPlugin.h`
```cpp
#pragma once

#include <QObject>
#include <QtPlugin>
#include <QWidget>
#include <QPointer>
#include <QCheckBox>
#include <QSlider>
#include <QLabel>
#include <QTimer>
#include <vector>
#include "OpenRGBPluginInterface.h"
#include "RGBController_CoolmoonUSB.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

class OpenRGBCoolmoonPlugin : public QObject, public OpenRGBPluginInterface {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID OpenRGBPluginInterface_IID FILE "OpenRGBCoolmoonPlugin.json")
    Q_INTERFACES(OpenRGBPluginInterface)

public:
    OpenRGBPluginInfo GetPluginInfo() override;
    unsigned int GetPluginAPIVersion() override;
    void Load(OpenRGBPluginAPIInterface* plugin_api_ptr) override;
    QWidget* GetWidget() override;
    QMenu* GetTrayMenu() override { return nullptr; }
    void Unload() override;

    void OnProfileAboutToLoad() override {}
    void OnProfileLoad(nlohmann::json /*profile_data*/) override {}
    nlohmann::json OnProfileSave() override { return nlohmann::json(); }
    unsigned char* OnSDKCommand(unsigned int /*pkt_id*/, unsigned char* /*pkt_data*/, unsigned int* /*pkt_size*/) override { return nullptr; }

    void ProfileManagerUpdated(unsigned int /*update_reason*/) override {}
    void ResourceManagerUpdated(unsigned int /*update_reason*/) override {}
    void SettingsManagerUpdated(unsigned int /*update_reason*/) override {}

private slots:
    void ApplyGPUFanCurve();

private:
    OpenRGBPluginAPIInterface* api = nullptr;
    std::vector<RGBController_CoolmoonUSB*> controllers;
    QWidget* dummy_widget = nullptr;

    QTimer* gpu_timer = nullptr;
    QPointer<QCheckBox> ui_chk_gpu_sync;
    QPointer<QSlider> ui_slider;
    QPointer<QLabel> ui_speed_lbl;

#ifdef _WIN32
    HMODULE h_nvml = nullptr;
    void* nvml_device = nullptr;
    bool nvml_initialized = false;
    typedef int (*nvml_device_get_temperature_t)(void*, int, unsigned int*);
    nvml_device_get_temperature_t pGetTemp = nullptr;
#endif

    void InitNVML();
    void CleanupNVML();
    int ReadGPUTemperature();
};
```

### 5.7. `OpenRGBCoolmoonPlugin.cpp`
```cpp
#include "OpenRGBCoolmoonPlugin.h"
#include "CoolmoonIcon.h"
#include <QCheckBox>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSettings>
#include <QSlider>
#include <QVBoxLayout>

typedef int (*nvml_init_t)();
typedef int (*nvml_shutdown_t)();
typedef int (*nvml_device_get_handle_by_index_t)(unsigned int, void**);

void OpenRGBCoolmoonPlugin::InitNVML() {
#ifdef _WIN32
    if (nvml_initialized) return;
    h_nvml = LoadLibraryA("nvml.dll");
    if (!h_nvml) return;

    auto pInit = (nvml_init_t)GetProcAddress(h_nvml, "nvmlInit_v2");
    if (!pInit) pInit = (nvml_init_t)GetProcAddress(h_nvml, "nvmlInit");
    auto pGetHandle = (nvml_device_get_handle_by_index_t)GetProcAddress(h_nvml, "nvmlDeviceGetHandleByIndex_v2");
    if (!pGetHandle) pGetHandle = (nvml_device_get_handle_by_index_t)GetProcAddress(h_nvml, "nvmlDeviceGetHandleByIndex");
    pGetTemp = (nvml_device_get_temperature_t)GetProcAddress(h_nvml, "nvmlDeviceGetTemperature");

    if (pInit && pGetHandle && pGetTemp && pInit() == 0) {
        if (pGetHandle(0, &nvml_device) == 0) {
            nvml_initialized = true;
        }
    }
#endif
}

void OpenRGBCoolmoonPlugin::CleanupNVML() {
#ifdef _WIN32
    if (h_nvml) {
        auto pShutdown = (nvml_shutdown_t)GetProcAddress(h_nvml, "nvmlShutdown");
        if (pShutdown) pShutdown();
        FreeLibrary(h_nvml);
        h_nvml = nullptr;
    }
    nvml_initialized = false;
    nvml_device = nullptr;
    pGetTemp = nullptr;
#endif
}

int OpenRGBCoolmoonPlugin::ReadGPUTemperature() {
#ifdef _WIN32
    if (!nvml_initialized || !nvml_device || !pGetTemp) {
        InitNVML();
        if (!nvml_initialized) return -1;
    }
    unsigned int temp = 0;
    if (pGetTemp(nvml_device, 0, &temp) == 0) {
        return static_cast<int>(temp);
    }
#endif
    return -1;
}

void OpenRGBCoolmoonPlugin::ApplyGPUFanCurve() {
    int temp = ReadGPUTemperature();
    if (temp < 0) return;

    // Fan curve: <= 40C -> 30%, >= 80C -> 100%, linear 40..80C
    int pct = 30;
    if (temp <= 40) {
        pct = 30;
    } else if (temp >= 80) {
        pct = 100;
    } else {
        pct = 30 + (temp - 40) * 70 / 40;
    }

    for (auto* ctrl : controllers) {
        if (ctrl && ctrl->GetDriver()) {
            ctrl->GetDriver()->SetFanControlMode(1); // 1 = Manual/Software PWM
            ctrl->GetDriver()->SetFanSpeed(static_cast<uint8_t>(pct));
        }
    }

    if (ui_chk_gpu_sync) {
        ui_chk_gpu_sync->setText(QString("GPU Temperature Sync (Suhu GPU: %1°C -> PWM: %2%)").arg(temp).arg(pct));
    }
    if (ui_slider && ui_speed_lbl) {
        ui_slider->blockSignals(true);
        ui_slider->setValue(pct);
        ui_slider->blockSignals(false);
        ui_speed_lbl->setText(QString::number(pct) + "%");
    }
}

OpenRGBPluginInfo OpenRGBCoolmoonPlugin::GetPluginInfo() {
    OpenRGBPluginInfo info;
    info.Name            = "Coolmoon Custom Fan ARGB Plugin";
    info.Description     = "Native USB HID driver untuk kipas Coolmoon USB (Auto-Detect MCU & Per-LED & Fan Control)";
    info.Version         = "1.4.0";
    info.Commit          = "1.4.0";
    info.URL             = "https://github.com/praseetyaa/Coolmoon-V10-OpenRGB-Plugin";
    info.Location        = OPENRGB_PLUGIN_LOCATION_SETTINGS;
    info.Label           = "Coolmoon USB";
    info.ProtocolVersion = 0;

    QImage icon          = GetCoolmoonIcon();
    info.Icon            = icon;
    info.TabIcon         = icon.scaled(24, 24, Qt::KeepAspectRatio, Qt::SmoothTransformation);

    return info;
}

unsigned int OpenRGBCoolmoonPlugin::GetPluginAPIVersion() {
    return OPENRGB_PLUGIN_API_VERSION; // API v5 (OpenRGB 1.0+)
}

void OpenRGBCoolmoonPlugin::Load(OpenRGBPluginAPIInterface* plugin_api_ptr) {
    api = plugin_api_ptr;
    hid_init();

    struct hid_device_info* devs = hid_enumerate(COOLMOON_VID, COOLMOON_PID);
    struct hid_device_info* cur  = devs;

    while (cur) {
        if (cur->usage_page >= 0xFF00 || cur->interface_number == 0) {
            hid_device* handle = hid_open_path(cur->path);
            if (handle) {
                auto drv = std::make_shared<CoolmoonUSBDriver>(handle, cur->path);

                // Auto-read port config dari hardware MCU
                std::vector<CoolmoonPort> port_map = drv->ReadFanConfig();
                if (port_map.empty()) {
                    // Fallback jika MCU belum/tidak merespon
                    port_map = {
                        {0, "Port 1 (Fan)",       200,  8},
                        {1, "Port 2 (Fan)",       200,  8},
                        {2, "Port 3 (Fan)",       200, 10},
                        {3, "Port 4 (Fan)",       200,  8},
                        {4, "Port 5 (Fan)",       200, 10},
                        {8, "Port 9 (Strip 72)",  200, 72},
                        {9, "Port 10 (Strip 18)", 200, 18},
                    };
                }
                auto* ctrl = new RGBController_CoolmoonUSB(drv, std::move(port_map));
                controllers.push_back(ctrl);

                // Auto-restore pengaturan fan speed & sync saat OpenRGB startup
                QSettings settings("OpenRGB", "CoolmoonPlugin");
                int saved_speed     = settings.value("fan_speed", 50).toInt();
                bool saved_sync     = settings.value("mobo_sync", false).toBool();
                bool saved_gpu_sync = settings.value("gpu_sync", false).toBool();

                if (saved_sync) {
                    drv->SetFanControlMode(0); // 0 = Motherboard PWM Sync
                    drv->SetFanSpeed(0);
                } else if (saved_gpu_sync) {
                    drv->SetFanControlMode(1); // 1 = Manual/Software
                    if (!gpu_timer) {
                        gpu_timer = new QTimer(this);
                        QObject::connect(gpu_timer, &QTimer::timeout, this, &OpenRGBCoolmoonPlugin::ApplyGPUFanCurve);
                    }
                    gpu_timer->start(2000);
                    ApplyGPUFanCurve();
                } else {
                    drv->SetFanControlMode(1); // 1 = Manual/Software
                    drv->SetFanSpeed(static_cast<uint8_t>(saved_speed));
                }

                RGBController_Setup setup = ctrl->CreateSetup();
                RGBControllerInterface* iface = api->CreateVirtualRGBController(&setup);
                ctrl->SetControllerInterface(iface);
                api->RegisterVirtualRGBController(iface);
                break;
            }
        }
        cur = cur->next;
    }
    hid_free_enumeration(devs);
}

QWidget* OpenRGBCoolmoonPlugin::GetWidget() {
    if (!dummy_widget) {
        dummy_widget = new QWidget();
        QObject::connect(dummy_widget, &QObject::destroyed, [this]() {
            ui_chk_gpu_sync = nullptr;
            ui_slider = nullptr;
            ui_speed_lbl = nullptr;
            dummy_widget = nullptr;
        });

        auto* main_layout = new QVBoxLayout(dummy_widget);
        main_layout->setAlignment(Qt::AlignTop);

        // Header
        auto* title_lbl = new QLabel("<h2>Coolmoon USB Fan & ARGB Controller</h2>", dummy_widget);
        main_layout->addWidget(title_lbl);

        auto* desc_lbl = new QLabel("Native hardware driver untuk OpenRGB. Kontrol pencahayaan ARGB dan kecepatan kipas.", dummy_widget);
        desc_lbl->setStyleSheet("color: #888; margin-bottom: 12px;");
        main_layout->addWidget(desc_lbl);

        // Group: Fan Speed Control
        auto* fan_group = new QGroupBox("Fan Speed Control (PWM)", dummy_widget);
        auto* fan_layout = new QVBoxLayout(fan_group);

        // Load persistent settings
        QSettings settings("OpenRGB", "CoolmoonPlugin");
        int saved_speed     = settings.value("fan_speed", 50).toInt();
        bool saved_sync     = settings.value("mobo_sync", false).toBool();
        bool saved_gpu_sync = settings.value("gpu_sync", false).toBool();

        // Slider Row
        auto* slider_row = new QHBoxLayout();
        auto* slider_label = new QLabel("Kecepatan Kipas:", fan_group);
        auto* speed_val_lbl = new QLabel(QString::number(saved_speed) + "%", fan_group);
        speed_val_lbl->setStyleSheet("font-weight: bold; min-width: 45px;");

        auto* slider = new QSlider(Qt::Horizontal, fan_group);
        slider->setRange(0, 100);
        slider->setValue(saved_speed);
        slider->setTickInterval(10);
        slider->setTickPosition(QSlider::TicksBelow);

        ui_slider = slider;
        ui_speed_lbl = speed_val_lbl;

        slider_row->addWidget(slider_label);
        slider_row->addWidget(slider, 1);
        slider_row->addWidget(speed_val_lbl);
        fan_layout->addLayout(slider_row);

        // Preset Buttons Row
        auto* btn_row = new QHBoxLayout();
        auto* btn_silent = new QPushButton("Silent (30%)", fan_group);
        auto* btn_normal = new QPushButton("Normal (60%)", fan_group);
        auto* btn_turbo  = new QPushButton("Turbo (85%)", fan_group);
        auto* btn_max    = new QPushButton("Full Speed (100%)", fan_group);

        btn_row->addWidget(btn_silent);
        btn_row->addWidget(btn_normal);
        btn_row->addWidget(btn_turbo);
        btn_row->addWidget(btn_max);
        fan_layout->addLayout(btn_row);

        // Motherboard PWM Sync Checkbox
        auto* chk_sync = new QCheckBox("Motherboard PWM Sync (Gunakan sinyal PWM kabel header Motherboard)", fan_group);
        chk_sync->setStyleSheet("margin-top: 10px;");
        chk_sync->setChecked(saved_sync);
        fan_layout->addWidget(chk_sync);

        // GPU Temperature Sync Checkbox
        ui_chk_gpu_sync = new QCheckBox("GPU Temperature Sync (Ikuti suhu GPU NVIDIA)", fan_group);
        ui_chk_gpu_sync->setStyleSheet("margin-top: 6px;");
        ui_chk_gpu_sync->setChecked(saved_gpu_sync);
        fan_layout->addWidget(ui_chk_gpu_sync);

        main_layout->addWidget(fan_group);

        // Initial enabled state
        bool manual_active = !saved_sync && !saved_gpu_sync;
        slider->setEnabled(manual_active);
        btn_silent->setEnabled(manual_active);
        btn_normal->setEnabled(manual_active);
        btn_turbo->setEnabled(manual_active);
        btn_max->setEnabled(manual_active);
        chk_sync->setEnabled(!saved_gpu_sync);
        ui_chk_gpu_sync->setEnabled(!saved_sync);

        // Wire Slider & Buttons to Hardware Driver + Autosave
        QObject::connect(slider, &QSlider::valueChanged, [this, speed_val_lbl](int val) {
            speed_val_lbl->setText(QString::number(val) + "%");
            QSettings settings("OpenRGB", "CoolmoonPlugin");
            settings.setValue("fan_speed", val);

            for (auto* ctrl : controllers) {
                if (ctrl && ctrl->GetDriver()) {
                    ctrl->GetDriver()->SetFanSpeed(static_cast<uint8_t>(val));
                }
            }
        });

        auto set_preset = [slider](int val) {
            slider->setValue(val);
        };
        QObject::connect(btn_silent, &QPushButton::clicked, [set_preset]() { set_preset(30); });
        QObject::connect(btn_normal, &QPushButton::clicked, [set_preset]() { set_preset(60); });
        QObject::connect(btn_turbo,  &QPushButton::clicked, [set_preset]() { set_preset(85); });
        QObject::connect(btn_max,    &QPushButton::clicked, [set_preset]() { set_preset(100); });

        // Wire Motherboard PWM Sync
        QObject::connect(chk_sync, &QCheckBox::toggled, [this, chk_sync, slider, btn_silent, btn_normal, btn_turbo, btn_max](bool checked) {
            QSettings settings("OpenRGB", "CoolmoonPlugin");
            settings.setValue("mobo_sync", checked);

            if (checked && ui_chk_gpu_sync && ui_chk_gpu_sync->isChecked()) {
                ui_chk_gpu_sync->setChecked(false);
            }
            if (ui_chk_gpu_sync) {
                ui_chk_gpu_sync->setEnabled(!checked);
            }

            bool manual_on = !checked && !(ui_chk_gpu_sync && ui_chk_gpu_sync->isChecked());
            slider->setEnabled(manual_on);
            btn_silent->setEnabled(manual_on);
            btn_normal->setEnabled(manual_on);
            btn_turbo->setEnabled(manual_on);
            btn_max->setEnabled(manual_on);

            for (auto* ctrl : controllers) {
                if (ctrl && ctrl->GetDriver()) {
                    if (checked) {
                        ctrl->GetDriver()->SetFanControlMode(0); // 0 = Motherboard PWM Sync
                        ctrl->GetDriver()->SetFanSpeed(0);
                    } else if (manual_on) {
                        ctrl->GetDriver()->SetFanControlMode(1); // 1 = Manual/Software
                        ctrl->GetDriver()->SetFanSpeed(static_cast<uint8_t>(slider->value()));
                    }
                }
            }
        });

        // Wire GPU Temperature Sync
        QObject::connect(ui_chk_gpu_sync, &QCheckBox::toggled, [this, chk_sync, slider, btn_silent, btn_normal, btn_turbo, btn_max](bool checked) {
            QSettings settings("OpenRGB", "CoolmoonPlugin");
            settings.setValue("gpu_sync", checked);

            if (checked && chk_sync->isChecked()) {
                chk_sync->setChecked(false);
            }
            chk_sync->setEnabled(!checked);

            bool manual_on = !checked && !chk_sync->isChecked();
            slider->setEnabled(manual_on);
            btn_silent->setEnabled(manual_on);
            btn_normal->setEnabled(manual_on);
            btn_turbo->setEnabled(manual_on);
            btn_max->setEnabled(manual_on);

            if (checked) {
                if (!gpu_timer) {
                    gpu_timer = new QTimer(this);
                    QObject::connect(gpu_timer, &QTimer::timeout, this, &OpenRGBCoolmoonPlugin::ApplyGPUFanCurve);
                }
                gpu_timer->start(2000);
                ApplyGPUFanCurve();
            } else {
                if (gpu_timer) {
                    gpu_timer->stop();
                }
                if (ui_chk_gpu_sync) {
                    ui_chk_gpu_sync->setText("GPU Temperature Sync (Ikuti suhu GPU NVIDIA)");
                }
                if (manual_on) {
                    for (auto* ctrl : controllers) {
                        if (ctrl && ctrl->GetDriver()) {
                            ctrl->GetDriver()->SetFanControlMode(1);
                            ctrl->GetDriver()->SetFanSpeed(static_cast<uint8_t>(slider->value()));
                        }
                    }
                }
            }
        });

        if (saved_gpu_sync) {
            ApplyGPUFanCurve();
        }

        main_layout->addStretch();
    }
    return dummy_widget;
}

void OpenRGBCoolmoonPlugin::Unload() {
    if (gpu_timer) {
        gpu_timer->stop();
        delete gpu_timer;
        gpu_timer = nullptr;
    }
    CleanupNVML();

    for (auto* ctrl : controllers) {
        if (api && ctrl->GetControllerInterface()) {
            api->UnregisterVirtualRGBControllerInThread(ctrl->GetControllerInterface());
            api->DeleteVirtualRGBController(ctrl->GetControllerInterface());
        }
        delete ctrl;
    }
    controllers.clear();
    hid_exit();

    if (dummy_widget) {
        delete dummy_widget;
        dummy_widget = nullptr;
    }
}
```
