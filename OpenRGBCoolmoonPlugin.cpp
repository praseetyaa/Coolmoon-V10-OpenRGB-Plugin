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

    if (pct != last_gpu_pct) {
        last_gpu_pct = pct;
        for (auto* ctrl : controllers) {
            if (ctrl && ctrl->GetDriver()) {
                ctrl->GetDriver()->SetFanSpeed(static_cast<uint8_t>(pct));
            }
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
                    last_gpu_pct = -1;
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
                last_gpu_pct = -1;
                for (auto* ctrl : controllers) {
                    if (ctrl && ctrl->GetDriver()) {
                        ctrl->GetDriver()->SetFanControlMode(1); // 1 = Manual/Software PWM
                    }
                }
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
