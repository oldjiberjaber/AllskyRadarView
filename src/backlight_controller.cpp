#include "backlight_controller.h"
#include <ArduinoJson.h>
#include <math.h>
#include <strings.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

// File-scope state and JSON document (kept off FreeRTOS task stacks).
// ArduinoJson v7 JsonDocument is heap-backed and dynamically sized, handling
// 13+ keys in the Zigbee2MQTT StudyMotion payload without overflowing <256>.
static SemaphoreHandle_t s_mutex = nullptr;
static JsonDocument s_z2mDoc;
static BacklightSnapshot s_state = { true, true, 0.0f, 0UL, 50, 56 };
static uint8_t s_minPct = 10;
static uint8_t s_maxPct = 100;
static bool s_dirty = true;
static int s_currentPwm = -1;
static unsigned long s_lastRampMs = 0;

static bool equalsIgnoreCase(const char *s, size_t len, const char *lit) {
    size_t litLen = strlen(lit);
    return (len == litLen) && (strncasecmp(s, lit, litLen) == 0);
}

static uint8_t computeBrightnessPct(bool presence, bool online, float lux, unsigned long luxTs, uint8_t minPct, uint8_t maxPct) {
    if (!presence && online) {
        return 0;
    }
    if (luxTs == 0) {
        if (50 < minPct) return minPct;
        if (50 > maxPct) return maxPct;
        return 50;
    }
    if (lux <= 5.0f) {
        return minPct;
    }
    if (lux >= 1000.0f) {
        return maxPct;
    }
    float u = powf((lux - 5.0f) / 995.0f, 0.42f);
    float raw = (float)minPct + (float)(maxPct - minPct) * u;
    if (raw < (float)minPct) raw = (float)minPct;
    if (raw > (float)maxPct) raw = (float)maxPct;
    return (uint8_t)lroundf(raw);
}

static uint8_t mapPctToPwm(uint8_t pct) {
    if (pct == 0) {
        return 0;
    }
    if (pct < 1) pct = 1;
    if (pct > 100) pct = 100;
    float pwmF = 255.0f * powf((float)pct / 100.0f, 2.2f);
    if (pwmF < 6.0f) pwmF = 6.0f;
    if (pwmF > 255.0f) pwmF = 255.0f;
    return (uint8_t)lroundf(pwmF);
}

static void recalculateLocked() {
    uint8_t newPct = computeBrightnessPct(
        s_state.studyPresence,
        s_state.studyMotionOnline,
        s_state.localLux,
        s_state.luxTimestamp,
        s_minPct,
        s_maxPct
    );
    uint8_t newPwm = mapPctToPwm(newPct);
    if (newPct != s_state.activePct || newPwm != s_state.activePwm) {
        s_state.activePct = newPct;
        s_state.activePwm = newPwm;
        s_dirty = true;
    }
}

void BacklightController::init() {
    if (!s_mutex) {
        s_mutex = xSemaphoreCreateMutex();
    }
    reset();
    s_currentPwm = -1;
    s_lastRampMs = 0;
}

void BacklightController::reset() {
    if (s_mutex && xSemaphoreTake(s_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        s_state.studyPresence = true;
        s_state.studyMotionOnline = true;
        s_state.localLux = 0.0f;
        s_state.luxTimestamp = 0UL;
        recalculateLocked();
        s_dirty = true;
        xSemaphoreGive(s_mutex);
    } else {
        s_state = { true, true, 0.0f, 0UL, 50, 56 };
        s_dirty = true;
    }
}

void BacklightController::setAutoRange(uint8_t minPct, uint8_t maxPct) {
    if (minPct < 5) minPct = 5;
    if (minPct > 80) minPct = 80;
    if (maxPct < 20) maxPct = 20;
    if (maxPct > 100) maxPct = 100;
    if (maxPct < minPct) maxPct = minPct;

    if (s_mutex && xSemaphoreTake(s_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        s_minPct = minPct;
        s_maxPct = maxPct;
        recalculateLocked();
        xSemaphoreGive(s_mutex);
    } else {
        s_minPct = minPct;
        s_maxPct = maxPct;
        recalculateLocked();
    }
}

void BacklightController::handleMotionMessage(const char *payload, size_t len) {
    if (!payload || len == 0) return;

    s_z2mDoc.clear();
    DeserializationError err = deserializeJson(s_z2mDoc, payload, len);
    if (err) {
        Serial.printf("[BACKLIGHT] StudyMotion JSON parse error: %s\n", err.c_str());
        s_z2mDoc.clear();
        return;
    }

    bool hasPresence = false;
    bool presenceVal = true;
    JsonVariantConst presVar = s_z2mDoc["presence"];
    if (!presVar.isNull()) {
        if (presVar.is<bool>()) {
            presenceVal = presVar.as<bool>();
            hasPresence = true;
        } else if (presVar.is<int>()) {
            presenceVal = (presVar.as<int>() != 0);
            hasPresence = true;
        } else if (presVar.is<const char*>()) {
            const char *ps = presVar.as<const char*>();
            size_t plen = strlen(ps);
            if (equalsIgnoreCase(ps, plen, "true") || equalsIgnoreCase(ps, plen, "1") || equalsIgnoreCase(ps, plen, "on")) {
                presenceVal = true;
                hasPresence = true;
            } else if (equalsIgnoreCase(ps, plen, "false") || equalsIgnoreCase(ps, plen, "0") || equalsIgnoreCase(ps, plen, "off")) {
                presenceVal = false;
                hasPresence = true;
            }
        }
    }

    bool hasLux = false;
    float luxVal = 0.0f;
    JsonVariantConst luxVar = s_z2mDoc["illuminance"];
    if (!luxVar.isNull() && (luxVar.is<float>() || luxVar.is<int>())) {
        luxVal = luxVar.as<float>();
        hasLux = true;
    }

    s_z2mDoc.clear();

    bool logPresence = true;
    bool logOnline = true;
    float logLux = 0.0f;
    uint8_t logPct = 50;
    uint8_t logPwm = 119;

    if (!s_mutex || xSemaphoreTake(s_mutex, pdMS_TO_TICKS(100)) != pdTRUE) {
        Serial.println("[BACKLIGHT] Failed to acquire mutex for StudyMotion update");
        return;
    }

    s_state.studyMotionOnline = true;
    if (hasPresence) {
        s_state.studyPresence = presenceVal;
    }
    if (hasLux) {
        s_state.localLux = luxVal;
        unsigned long now = millis();
        s_state.luxTimestamp = (now == 0) ? 1UL : now;
    }
    recalculateLocked();

    logPresence = s_state.studyPresence;
    logOnline = s_state.studyMotionOnline;
    logLux = s_state.localLux;
    logPct = s_state.activePct;
    logPwm = s_state.activePwm;
    xSemaphoreGive(s_mutex);

    Serial.printf("[BACKLIGHT] StudyMotion: presence=%s online=%s lux=%.1f -> %u%% (PWM %u/255)\n",
        logPresence ? "true" : "false",
        logOnline ? "true" : "false",
        logLux,
        (unsigned int)logPct,
        (unsigned int)logPwm);
}

void BacklightController::handleAvailabilityMessage(const char *payload, size_t len) {
    if (!payload || len == 0) return;

    const char *start = payload;
    const char *end = payload + len;
    while (start < end && (*start == ' ' || *start == '\t' || *start == '\r' || *start == '\n')) {
        start++;
    }
    while (end > start && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r' || end[-1] == '\n')) {
        end--;
    }
    size_t trimmedLen = (size_t)(end - start);
    if (trimmedLen == 0) return;

    bool parsed = false;
    bool online = true;

    if (*start == '{') {
        s_z2mDoc.clear();
        DeserializationError err = deserializeJson(s_z2mDoc, start, trimmedLen);
        if (!err) {
            JsonVariantConst stateVar = s_z2mDoc["state"];
            if (!stateVar.isNull()) {
                if (stateVar.is<const char*>()) {
                    const char *st = stateVar.as<const char*>();
                    size_t stLen = strlen(st);
                    if (equalsIgnoreCase(st, stLen, "online") || equalsIgnoreCase(st, stLen, "1")) {
                        online = true;
                        parsed = true;
                    } else if (equalsIgnoreCase(st, stLen, "offline") || equalsIgnoreCase(st, stLen, "0")) {
                        online = false;
                        parsed = true;
                    }
                } else if (stateVar.is<bool>()) {
                    online = stateVar.as<bool>();
                    parsed = true;
                } else if (stateVar.is<int>()) {
                    online = (stateVar.as<int>() != 0);
                    parsed = true;
                }
            }
        }
        s_z2mDoc.clear();
    } else {
        if (equalsIgnoreCase(start, trimmedLen, "online") || equalsIgnoreCase(start, trimmedLen, "1")) {
            online = true;
            parsed = true;
        } else if (equalsIgnoreCase(start, trimmedLen, "offline") || equalsIgnoreCase(start, trimmedLen, "0")) {
            online = false;
            parsed = true;
        }
    }

    if (!parsed) {
        Serial.printf("[BACKLIGHT] Unrecognized availability payload (%u bytes)\n", (unsigned int)trimmedLen);
        return;
    }

    uint8_t logPct = 50;
    uint8_t logPwm = 119;

    if (!s_mutex || xSemaphoreTake(s_mutex, pdMS_TO_TICKS(100)) != pdTRUE) {
        Serial.println("[BACKLIGHT] Failed to acquire mutex for availability update");
        return;
    }

    s_state.studyMotionOnline = online;
    recalculateLocked();
    logPct = s_state.activePct;
    logPwm = s_state.activePwm;
    xSemaphoreGive(s_mutex);

    Serial.printf("[BACKLIGHT] StudyMotion availability: %s -> %u%% (PWM %u/255)\n",
        online ? "online" : "offline",
        (unsigned int)logPct,
        (unsigned int)logPwm);
}

void BacklightController::applyIfNeeded(lgfx::LGFX_Device &gfx, const AppConfig &cfg, bool force) {
    uint8_t activePwm = 56;

    if (s_mutex && xSemaphoreTake(s_mutex, pdMS_TO_TICKS(20)) == pdTRUE) {
        activePwm = s_state.activePwm;
        s_dirty = false;
        xSemaphoreGive(s_mutex);
    } else {
        activePwm = s_state.activePwm;
    }

    bool motionAuto = (cfg.auto_brightness != 0) && (cfg.motion_topic[0] != '\0');
    uint8_t targetPwm = motionAuto ? activePwm : cfg.brightness;

    if (force || s_currentPwm < 0 || !motionAuto) {
        if (force || (int)targetPwm != s_currentPwm) {
            // LovyanGFX Light_PWM::setBrightness(0) writes LEDC duty 0 directly with no minimum floor.
            gfx.setBrightness(targetPwm);
            s_currentPwm = (int)targetPwm;
            s_lastRampMs = millis();
            Serial.printf("[BACKLIGHT] Applied PWM %u/255 (%s)\n", (unsigned int)targetPwm, motionAuto ? "auto" : "manual");
        }
    } else if (s_currentPwm != (int)targetPwm) {
        unsigned long now = millis();
        if (now - s_lastRampMs >= 20UL) {
            int diff = (int)targetPwm - s_currentPwm;
            int step = abs(diff) / 10;
            if (step < 1) step = 1;
            if (step > 12) step = 12;
            s_currentPwm += (diff > 0) ? step : -step;
            if ((diff > 0 && s_currentPwm > (int)targetPwm) ||
                (diff < 0 && s_currentPwm < (int)targetPwm)) {
                s_currentPwm = (int)targetPwm;
            }
            gfx.setBrightness((uint8_t)s_currentPwm);
            s_lastRampMs = now;
            if (s_currentPwm == (int)targetPwm) {
                Serial.printf("[BACKLIGHT] Ramped PWM to %u/255 (auto)\n", (unsigned int)targetPwm);
            }
        }
    }
}

BacklightSnapshot BacklightController::getSnapshot() {
    BacklightSnapshot copy = { true, true, 0.0f, 0UL, 50, 119 };
    if (s_mutex && xSemaphoreTake(s_mutex, pdMS_TO_TICKS(50)) == pdTRUE) {
        copy = s_state;
        xSemaphoreGive(s_mutex);
    } else {
        copy = s_state;
    }
    return copy;
}

const char* BacklightController::getStatusText(const BacklightSnapshot &snap, const AppConfig &cfg) {
    if (!cfg.auto_brightness || cfg.motion_topic[0] == '\0') {
        return "Manual (Motion Sensor Disabled)";
    }
    if (!snap.studyMotionOnline) {
        return "Sensor Offline (Fallback ON)";
    }
    if (!snap.studyPresence) {
        return "OFF (No Presence)";
    }
    return "Auto (Presence Detected)";
}
