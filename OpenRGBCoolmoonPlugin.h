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
    int last_gpu_pct = -1;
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
