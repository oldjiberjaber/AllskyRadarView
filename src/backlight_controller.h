#pragma once
#include <Arduino.h>
#define LGFX_USE_V1
#include <LovyanGFX.hpp>
#include "config_manager.h"

static constexpr const char* DEFAULT_MOTION_TOPIC = "zigbee2mqtt/StudyMotion";

struct BacklightSnapshot {
    bool studyPresence;
    bool studyMotionOnline;
    float localLux;
    unsigned long luxTimestamp;
    uint8_t activePct;
    uint8_t activePwm;
};

class BacklightController {
public:
    static void init();
    static void reset();
    static void setAutoRange(uint8_t minPct, uint8_t maxPct);
    static void handleMotionMessage(const char *payload, size_t len);
    static void handleAvailabilityMessage(const char *payload, size_t len);
    static void applyIfNeeded(lgfx::LGFX_Device &gfx, const AppConfig &cfg, bool force = false);
    static BacklightSnapshot getSnapshot();
    static const char* getStatusText(const BacklightSnapshot &snap, const AppConfig &cfg);
};
