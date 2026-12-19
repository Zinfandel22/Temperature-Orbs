#include <Arduino.h>
#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <memory>
#include <new>
#include <stdlib.h>
#include <sys/time.h>
#include <time.h>

#if __has_include("BlynkSettings.h")
#include "BlynkSettings.h"
#else
#include "BlynkSettings.example.h"
#endif

#ifndef HUB_BLYNK_SERVER
#define HUB_BLYNK_SERVER "blynk.cloud"
#endif
#if defined(BLYNK_AUTH_TOKEN)
#error "Remove BLYNK_AUTH_TOKEN from BlynkSettings.h; Blynk app provisioning supplies it."
#endif

#ifndef BLYNK_FIRMWARE_VERSION
#error "Define BLYNK_FIRMWARE_VERSION in BlynkSettings.h."
#endif
#define BLYNK_PRINT Serial
#include <BlynkEdgent.h>
#include "BoardConfig.h"
// GPIO 2 is reserved as BUSY_PIN on this board, not an Edgent status LED.
#if defined(BOARD_LED_PIN) && BOARD_LED_PIN == BUSY_PIN
#undef BOARD_LED_PIN
#endif
#include "Interaction.h"
#include "HubData.h"
#include "OrbDisplayLayout.h"
#include "OrbData.h"
#include "StartupAnimation.h"
#include "TemperatureHistory.h"
#include <ArduinoHttpClient.h>
#include <ESP_SSLClient.h>
#include <OneButton.h>
#include <TFT_eSPI.h>
#include <WiFi.h>
#include <esp_heap_caps.h>
#include <esp_timer.h>
#if defined(__GNUC__) && !defined(__clang__) && __GNUC__ >= 11
// LVGL 8 combines enum types in an inline header function.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-enum-enum-conversion"
#endif
#include <lvgl.h>
#if defined(__GNUC__) && !defined(__clang__) && __GNUC__ >= 11
#pragma GCC diagnostic pop
#endif

namespace {
constexpr size_t displayCount = 5;
constexpr size_t drawBufferLines = 5;
constexpr uint32_t syncIntervalMs = 10000;
constexpr uint32_t readingFreshMs = 60000;
constexpr uint32_t hubPollTaskStackBytes = 11264;
extern const uint8_t startupLogoStart[] asm("_binary_firmware_assets_startup_logo_bin_start");
extern const uint8_t startupLogoEnd[] asm("_binary_firmware_assets_startup_logo_bin_end");
int displayPins[displayCount] = {
    SCREEN_1_CS, SCREEN_2_CS, SCREEN_3_CS, SCREEN_4_CS, SCREEN_5_CS
};

TFT_eSPI tft;
lv_color_t drawPixels[SCREEN_SIZE * drawBufferLines];
lv_disp_draw_buf_t drawBuffer;
lv_disp_drv_t displayDrivers[displayCount];

struct OrbDisplay {
    lv_obj_t* screen;
    lv_obj_t* temperature;
    lv_obj_t* humidity;
    lv_obj_t* average;
    lv_obj_t* minimumMaximum;
    lv_obj_t* battery;
    lv_obj_t* contact;
    lv_obj_t* status;
    lv_obj_t* hubConnection;
    lv_obj_t* scaleMinimum;
    lv_obj_t* scaleMidpoint;
    lv_obj_t* scaleMaximum;
    char averageText[32];
    char minimumMaximumText[64];
    double temperatureValue;
    bool hasTemperature;
    int scaleDegrees;
};

OrbDisplay orbs[displayCount];
TemperatureHistory temperatureHistories[displayCount];
bool statisticsReadingValid[displayCount] = {};
uint32_t statisticsReadingTime = 0;
size_t currentTemperatureScale = 0;
lv_obj_t* startupLayers[displayCount] = {};
lv_obj_t* startupImages[displayCount] = {};
lv_img_dsc_t startupLogo = {};
bool startupAnimationActive = false;
bool startupAnimationStarted = false;
uint32_t startupAnimationStartMs = 0;
uint32_t startupAnimationFrameMs = 0;
NodeAge nodeAges[displayCount - 1];
NodeStatus nodeStatuses[displayCount - 1] = {};
bool edgentStarted = false;
bool wasBlynkConnected = false;
bool firmwareVersionSent = false;
bool timeConfigured = false;
bool timeWarningLogged = false;
bool hubUpdatePending = false;
HubMirror hubMirror;
bool hubTokenConfirmed = false;
uint32_t lastMirrorWriteMs = 0;
uint32_t timeConfigStarted = 0;
int64_t hubUpdateReceivedUs = 0;

struct HubPollResult {
    HubReadings readings;
    uint32_t tokenGeneration;
    bool success;
    bool connectionConfirmedOnline;
    HubConnection connection;
    uint32_t receivedMs;
};

QueueHandle_t hubResults = nullptr;
TaskHandle_t hubPollTask = nullptr;
portMUX_TYPE hubTokenMux = portMUX_INITIALIZER_UNLOCKED;
char hubToken[33] = {};
uint32_t hubTokenGeneration = 0;
OneButton leftButtonLog;
OneButton middleButton;
OneButton rightButton(BUTTON_RIGHT_PIN, false);

void logHeap(const char* label) {
    constexpr uint32_t heapCaps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
    Serial.printf("Heap [%s]: %u free, %u largest block, %u minimum ever\n", label,
                  static_cast<unsigned>(heap_caps_get_free_size(heapCaps)),
                  static_cast<unsigned>(heap_caps_get_largest_free_block(heapCaps)),
                  static_cast<unsigned>(heap_caps_get_minimum_free_size(heapCaps)));
}

bool validHubServer() {
    const char* server = HUB_BLYNK_SERVER;
    const size_t serverLength = strlen(server);
    const char suffix[] = ".blynk.cloud";
    if (strcmp(server, "blynk.cloud") != 0 &&
        (serverLength <= sizeof(suffix) - 1 ||
         strcmp(server + serverLength - (sizeof(suffix) - 1), suffix) != 0)) return false;
    for (const char* c = server; *c; ++c) {
        if (!isalnum(static_cast<unsigned char>(*c)) && *c != '-' && *c != '.') return false;
    }
    return true;
}

class HubTransport : public WiFiClient {
public:
    using WiFiClient::connect;
    using WiFiClient::read;

    int connect(const char* host, uint16_t port) override {
        attempted = true;
        connectedToServer = WiFiClient::connect(host, port) > 0;
        if (!connectedToServer) return 0;

        // NetworkClient allocates its receive buffer lazily on the first peek or read.
        WiFiClient::peek();
        if (!WiFiClient::connected()) {
            Serial.println("Hub TCP receive buffer initialization failed or connection closed");
            return 0;
        }
        return 1;
    }

    int available() override {
        const int count = WiFiClient::available();
        // ESP_SSLClient otherwise busy-waits without letting the idle task run.
        if (count == 0) vTaskDelay(1);
        return count;
    }

    int read(uint8_t* buffer, size_t size) override {
        const int count = WiFiClient::read(buffer, size);
        if (count > 0) receivedBytes += static_cast<size_t>(count);
        return count;
    }

    void resetDiagnostics() {
        attempted = false;
        connectedToServer = false;
        receivedBytes = 0;
    }

    bool attempted = false;
    bool connectedToServer = false;
    size_t receivedBytes = 0;
};

bool requestHub(HttpClient& http, HubTransport& transport, const char* endpoint, const char* token) {
    http.setHttpResponseTimeout(5000);
    http.setTimeout(5000);
    String path = "/external/api/";
    path += endpoint;
    path += "?token=";
    path += token;
    constexpr uint32_t heapCaps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
    const size_t freeBefore = heap_caps_get_free_size(heapCaps);
    const size_t largestBefore = heap_caps_get_largest_free_block(heapCaps);
    transport.resetDiagnostics();
    const uint32_t started = millis();
    const int requestResult = http.get(path);
    if (requestResult != 0) {
        Serial.printf("Hub %s HTTPS connection failed (%d)\n", endpoint, requestResult);
        Serial.println(!transport.attempted ? "Hub TCP connection was not attempted" :
                       transport.connectedToServer ? "Hub TCP connected; TLS setup or handshake failed" :
                       "Hub TCP connection failed (DNS, network, or server)");
        Serial.printf("Hub connection attempt: %lu ms, %u transport bytes received\n",
                      static_cast<unsigned long>(uint32_t(millis() - started)),
                      static_cast<unsigned>(transport.receivedBytes));
        http.stop();
        transport.stop();
        Serial.printf("Internal heap before HTTPS: %u bytes free, %u largest block; after cleanup: %u free, %u largest block\n",
                      static_cast<unsigned>(freeBefore), static_cast<unsigned>(largestBefore),
                      static_cast<unsigned>(heap_caps_get_free_size(heapCaps)),
                      static_cast<unsigned>(heap_caps_get_largest_free_block(heapCaps)));
        return false;
    }
    const int status = http.responseStatusCode();
    if (status != 200) {
        Serial.printf("Hub %s HTTPS request failed (status %d); check token and server region\n",
                      endpoint, status);
        http.stop();
        return false;
    }
    const int headers = http.skipResponseHeaders();
    if (headers != 0) {
        Serial.printf("Hub %s HTTPS response headers failed (%d)\n", endpoint, headers);
        http.stop();
        return false;
    }

    return true;
}

bool fetchHubReadings(HttpClient& http, HubTransport& transport, HubReadings& readings, const char* token) {
    if (!requestHub(http, transport, "getAll", token)) return false;
    JsonDocument filter;
    for (uint8_t pin : hubDataPins) {
        char key[5];
        snprintf(key, sizeof(key), "v%u", static_cast<unsigned>(pin));
        filter[key] = true;
    }
    JsonDocument document;
    const DeserializationError error = deserializeJson(document, http, DeserializationOption::Filter(filter));
    http.stop();
    if (error || !document.is<JsonObjectConst>()) {
        Serial.printf("Invalid Hub HTTPS response: %s\n", error ? error.c_str() : "expected JSON object");
        return false;
    }
    if (!decodeHubReadings(document.as<JsonObjectConst>(), readings)) {
        Serial.println("Hub HTTPS response contains no usable datastream values");
        return false;
    }
    return true;
}

HubConnection fetchHubConnection(HttpClient& http, HubTransport& transport, const char* token) {
    if (!requestHub(http, transport, "isHardwareConnected", token)) return HubConnection::Unknown;
    JsonDocument document;
    const DeserializationError error = deserializeJson(document, http);
    http.stop();
    const HubConnection connection = error ? HubConnection::Unknown :
                                     decodeHubConnection(document.as<JsonVariantConst>());
    if (connection == HubConnection::Unknown) {
        Serial.printf("Invalid Hub connection response: %s\n",
                      error ? error.c_str() : "expected boolean");
    }
    return connection;
}

void fetchHubPoll(HubPollResult& result, const char* token, const bssl::X509List& trustAnchors) {
    HubTransport transport;
    ESP_SSLClient network;
    network.setClient(&transport);
    network.setTrustAnchors(&trustAnchors);
    // Heap is tight beside Blynk's own TLS session; hub replies and the cert chain fit well under 8 KB.
    network.setBufferSizes(8192, 512);
    network.setHandshakeTimeout(10);
    network.setTimeout(5);
    if (!network.setSSLVersion(BR_TLS12, BR_TLS12)) {
        Serial.println("Failed to configure Hub HTTPS TLS version");
        return;
    }
    HttpClient http(network, HUB_BLYNK_SERVER, 443);
    result.success = fetchHubReadings(http, transport, result.readings, token);
    result.receivedMs = millis();
    result.connection = fetchHubConnection(http, transport, token);
    result.connectionConfirmedOnline = result.connection == HubConnection::Online;
    Serial.printf("Hub polling task stack low-water mark: %u bytes free\n",
                  static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));
}

void pollHubTask(void*) {
    std::unique_ptr<bssl::X509List> trustAnchors;
    HubConnectionTracker connectionTracker;
    uint32_t trackedTokenGeneration = 0;
    uint32_t consecutiveFailures = 0;
    constexpr uint32_t maxConsecutiveFailures = 30;
    for (;;) {
        char token[sizeof(hubToken)];
        HubPollResult result = {};
        portENTER_CRITICAL(&hubTokenMux);
        memcpy(token, hubToken, sizeof(token));
        result.tokenGeneration = hubTokenGeneration;
        portEXIT_CRITICAL(&hubTokenMux);
        if (result.tokenGeneration != trackedTokenGeneration) {
            connectionTracker.reset();
            trackedTokenGeneration = result.tokenGeneration;
        }
        if (!token[0]) {
            ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
            continue;
        }
        if (WiFi.status() != WL_CONNECTED) {
            Serial.println("Hub data unavailable: Wi-Fi disconnected");
        } else if (time(nullptr) < 1577836800) {
            Serial.println("Hub data unavailable: waiting for clock synchronization");
        } else {
            if (!trustAnchors) {
                trustAnchors.reset(new (std::nothrow) bssl::X509List);
                if (!trustAnchors || !trustAnchors->append(ROOT_CA_CERT) ||
                    trustAnchors->getCount() == 0) {
                    Serial.println("Failed to load Hub HTTPS trust anchors");
                    trustAnchors.reset();
                } else {
                    Serial.println("Hub HTTPS trust anchors loaded");
                }
            }
            if (trustAnchors) fetchHubPoll(result, token, *trustAnchors);
            connectionTracker.update(result.connection);
            // Heap fragmentation after long uptime can make TLS setup fail permanently; only a reboot recovers.
            if (result.success) {
                consecutiveFailures = 0;
            } else if (++consecutiveFailures >= maxConsecutiveFailures) {
                Serial.println("Hub polling failed repeatedly; restarting to recover heap/TLS state");
                delay(100);
                ESP.restart();
            }
        }
        result.connection = connectionTracker.status();
        static uint32_t lastHeapLogMs = 0;
        if (lastHeapLogMs == 0 || millis() - lastHeapLogMs >= 60000) {
            lastHeapLogMs = millis();
            logHeap("hub poll");
        }
        xQueueOverwrite(hubResults, &result);
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(syncIntervalMs));
    }
}

void updateHubReceiptTime() {
    if (!hubUpdatePending || !timeConfigured) return;

    timeval now;
    gettimeofday(&now, nullptr);
    if (now.tv_sec < 1577836800) return;

    const int64_t elapsedUs = esp_timer_get_time() - hubUpdateReceivedUs;
    const int64_t receivedUs = static_cast<int64_t>(now.tv_sec) * 1000000 +
                               now.tv_usec - elapsedUs;
    const time_t received = static_cast<time_t>(receivedUs / 1000000);
    tm localTime;
    char formatted[32];
    if (localtime_r(&received, &localTime) == nullptr ||
        strftime(formatted, sizeof(formatted), "Updated %H:%M %Z", &localTime) == 0) {
        Serial.println("Failed to format Hub update time");
        hubUpdatePending = false;
        return;
    }
    lv_label_set_text(orbs[0].contact, formatted);
    hubUpdatePending = false;
}

void recordBlynkUpdate() {
    hubUpdateReceivedUs = esp_timer_get_time();
    hubUpdatePending = true;
    lv_label_set_text(orbs[0].contact, "Updated --:--");
    updateHubReceiptTime();
}

void serviceTime() {
    if (!timeConfigured && WiFi.status() == WL_CONNECTED) {
        configTzTime("PST8PDT,M3.2.0,M11.1.0", "pool.ntp.org", "time.nist.gov");
        timeConfigured = true;
        timeConfigStarted = millis();
        Serial.println("Waiting for time synchronization");
    }
    if (hubUpdatePending) updateHubReceiptTime();
    if (timeConfigured && !timeWarningLogged &&
        time(nullptr) < 1577836800 && millis() - timeConfigStarted >= 60000) {
        Serial.println("Time synchronization not yet available");
        timeWarningLogged = true;
    }
}

void flushDisplay(lv_disp_drv_t* driver, const lv_area_t* area, lv_color_t* pixels) {
    const int pin = *static_cast<const int*>(driver->user_data);
    digitalWrite(pin, LOW);
    tft.pushImage(area->x1, area->y1, area->x2 - area->x1 + 1,
                  area->y2 - area->y1 + 1, &pixels->full);
    digitalWrite(pin, HIGH);
    lv_disp_flush_ready(driver);
}

void setStatusLabel(lv_obj_t* label, const char* status) {
    lv_color_t color = lv_color_white();
    if (strcmp(status, "Online") == 0) color = lv_color_hex(0x00ff00);
    else if (strcmp(status, "Offline") == 0 || strcmp(status, "Stale") == 0) color = lv_color_hex(0xffa500);
    else if (strcmp(status, "Unknown") == 0) color = lv_color_hex(0xff0000);
    lv_label_set_text(label, status);
    lv_obj_set_style_text_color(label, color, 0);
}

size_t hubReadingIndex(uint16_t pin) {
    for (size_t i = 0; i < hubDataPinCount; ++i) {
        if (hubDataPins[i] == pin) return i;
    }
    return hubDataPinCount;
}

const char* nodeStatusText(NodeStatus status) {
    switch (status) {
    case NodeStatus::Online: return "Online";
    case NodeStatus::Offline: return "Offline";
    case NodeStatus::Stale: return "Stale";
    case NodeStatus::Unknown:
    default: return "Unknown";
    }
}

void setNodeStatuses(NodeStatus status) {
    for (size_t i = 1; i < displayCount; ++i) {
        nodeStatuses[i - 1] = status;
        setStatusLabel(orbs[i].status, nodeStatusText(status));
    }
}

void applyNodeStatuses(HubConnection connection) {
    for (size_t i = 1; i < displayCount; ++i) {
        setStatusLabel(orbs[i].status,
                       nodeStatusText(effectiveNodeStatus(connection, nodeStatuses[i - 1])));
    }
}

void clearNodeStatuses() {
    setNodeStatuses(NodeStatus::Unknown);
}

void printReceivedNodeData(const HubReadings& readings, HubConnection connection) {
    for (uint8_t node = 1; node <= 4; ++node) {
        const uint16_t temperaturePin = node - 1;
        const size_t temperatureIndex = hubReadingIndex(temperaturePin);
        if (temperatureIndex == hubDataPinCount ||
            !(readings.present & (uint32_t{1} << temperatureIndex))) continue;

        const uint16_t contactPin = 9 + node;
        const size_t contactIndex = hubReadingIndex(contactPin);
        NodeStatus status = NodeStatus::Unknown;
        if (contactIndex != hubDataPinCount &&
            (readings.present & (uint32_t{1} << contactIndex))) {
            status = nodeStatusFromContact(readings.values[contactIndex]);
        }

        Serial.printf("Node %u | Connection State: %s | Temp: %s F | Virtual Pin: V%u\n",
                      static_cast<unsigned>(node),
                      nodeStatusText(effectiveNodeStatus(connection, status)),
                      readings.values[temperatureIndex],
                      static_cast<unsigned>(temperaturePin));
    }
}

void setHubConnectionLabel(HubConnection connection) {
    static HubConnection previous = HubConnection::Unknown;
    static bool initialized = false;
    if (initialized && connection == previous) return;
    initialized = true;
    previous = connection;
    const char* text = "Hub: Unknown";
    lv_color_t color = lv_color_hex(0xffa500);
    if (connection == HubConnection::Online) {
        text = "Hub: Online";
        color = lv_color_hex(0x00ff00);
    } else if (connection == HubConnection::Offline) {
        text = "Hub: Offline";
        color = lv_color_hex(0xff0000);
    } else if (connection == HubConnection::Stale) {
        text = "Hub: Stale";
    }
    lv_label_set_text(orbs[0].hubConnection, text);
    lv_obj_set_style_text_color(orbs[0].hubConnection, color, 0);
}

void refreshNodeAges() {
    const time_t now = time(nullptr);
    for (size_t i = 1; i < displayCount; ++i) {
        const int minutes = nodeAges[i - 1].minutes(now);
        if (minutes < 0) {
            lv_label_set_text(orbs[i].contact, "Age --:--");
        } else {
            lv_label_set_text_fmt(orbs[i].contact, "Age %02d:%02d",
                                  minutes / 60, minutes % 60);
        }
    }
}

void setHubToken(const char* text) {
    const bool valid = isValidHubToken(text);
    const char* nextToken = valid ? text : "";
    bool changed;
    portENTER_CRITICAL(&hubTokenMux);
    changed = strcmp(hubToken, nextToken) != 0;
    if (changed) {
        memcpy(hubToken, nextToken, strlen(nextToken) + 1);
        ++hubTokenGeneration;
    }
    portEXIT_CRITICAL(&hubTokenMux);

    hubTokenConfirmed = valid;
    if (changed || !valid) hubMirror.clear();
    if (!valid) {
        Serial.println("Hub token missing or invalid on V101; enter the Hub device token");
    } else if (changed) {
        Serial.println("Hub token received on V101");
    }
    if (changed || !valid) {
        for (bool& fresh : statisticsReadingValid) fresh = false;
        setHubConnectionLabel(HubConnection::Unknown);
        hubUpdatePending = false;
        clearNodeStatuses();
        for (NodeAge& age : nodeAges) age.clear();
        refreshNodeAges();
        if (hubPollTask) {
            lv_label_set_text(orbs[0].contact, valid ? "Waiting Hub data" : "Set Hub token");
            lv_obj_set_style_text_color(orbs[0].contact, lv_color_hex(0xffa500), 0);
            xTaskNotifyGive(hubPollTask);
        }
    }
}

void updateReading(uint16_t pin, const char* text, HubConnection connection);

void serviceHubResults() {
    if (!hubResults) return;
    HubPollResult result;
    if (xQueueReceive(hubResults, &result, 0) != pdTRUE) return;
    portENTER_CRITICAL(&hubTokenMux);
    const bool currentToken = hubToken[0] && result.tokenGeneration == hubTokenGeneration;
    portEXIT_CRITICAL(&hubTokenMux);
    if (!currentToken) return;
    setHubConnectionLabel(result.connection);
    for (bool& fresh : statisticsReadingValid) fresh = false;
    if (!result.success) {
        lv_label_set_text(orbs[0].contact, "Hub data stale");
        lv_obj_set_style_text_color(orbs[0].contact, lv_color_hex(0xffa500), 0);
        if (result.connection == HubConnection::Stale ||
            result.connection == HubConnection::Offline) {
            applyNodeStatuses(result.connection);
        } else {
            setNodeStatuses(NodeStatus::Unknown);
        }
        refreshNodeAges();
        return;
    }

    setNodeStatuses(NodeStatus::Unknown);
    hubMirror.update(result.readings);
    for (size_t i = 0; i < hubDataPinCount; ++i) {
        if (result.readings.present & (uint32_t{1} << i)) {
            updateReading(hubDataPins[i], result.readings.values[i], result.connection);
        } else {
            Serial.printf("Missing or invalid Hub value on V%u\n",
                          static_cast<unsigned>(hubDataPins[i]));
        }
    }
    statisticsReadingTime = result.receivedMs;
    for (size_t i = 0; i < displayCount; ++i) {
        const size_t temperatureIndex = hubReadingIndex(i == 0 ? 8 : i - 1);
        const size_t contactIndex = hubReadingIndex(9 + i);
        const bool temperaturePresent =
            result.readings.present & (uint32_t{1} << temperatureIndex);
        const bool contactPresent = result.readings.present & (uint32_t{1} << contactIndex);
        statisticsReadingValid[i] = eligibleTemperatureReading(
            result.connectionConfirmedOnline, temperaturePresent, i != 0, contactPresent,
            i == 0 ? NodeStatus::Unknown : nodeStatuses[i - 1],
            i == 0 ? -1 : nodeAges[i - 1].minutes(time(nullptr)));
    }
    printReceivedNodeData(result.readings, result.connection);
    refreshNodeAges();
    recordBlynkUpdate();
    const uint32_t allPresent = (uint32_t{1} << hubDataPinCount) - 1;
    if (result.readings.present != allPresent) {
        Serial.println("Hub data incomplete: missing or invalid datastream values");
        lv_label_set_text(orbs[0].contact, "Hub data incomplete");
        lv_obj_set_style_text_color(orbs[0].contact, lv_color_hex(0xffa500), 0);
    } else {
        lv_obj_set_style_text_color(orbs[0].contact, lv_color_white(), 0);
    }
}

void formatStatistic(char* text, size_t size, float value) {
    snprintf(text, size, fabs(value) < 1000 ? "%.1f" : "%.1e",
             static_cast<double>(value));
}

void serviceTemperatureHistory(uint32_t now) {
    static uint32_t lastService = 0;
    if (uint32_t(now - lastService) < 1000) return;
    lastService = now;
    for (size_t i = 0; i < displayCount; ++i) {
        if (uint32_t(now - statisticsReadingTime) > readingFreshMs)
            statisticsReadingValid[i] = false;
        const int age = i == 0 ? 0 : nodeAges[i - 1].minutes(time(nullptr));
        const bool fresh = statisticsReadingValid[i] &&
            (i == 0 || (age >= 0 && age < 30));
        if (!temperatureHistories[i].update(now, fresh, orbs[i].temperatureValue)) continue;
        const TemperatureHistory::Statistics stats = temperatureHistories[i].statistics();
        if (stats.count) {
            char average[16], minimum[16], maximum[16];
            formatStatistic(average, sizeof(average), stats.average);
            formatStatistic(minimum, sizeof(minimum), stats.minimum);
            formatStatistic(maximum, sizeof(maximum), stats.maximum);
            snprintf(orbs[i].averageText, sizeof(orbs[i].averageText),
                     "Avg\n%s", average);
            snprintf(orbs[i].minimumMaximumText, sizeof(orbs[i].minimumMaximumText),
                     "Min %s\nMax %s", minimum, maximum);
        } else {
            snprintf(orbs[i].averageText, sizeof(orbs[i].averageText), "Avg\n--.-");
            snprintf(orbs[i].minimumMaximumText, sizeof(orbs[i].minimumMaximumText),
                     "Min --.-\nMax --.-");
        }
        lv_label_set_text_static(orbs[i].average, orbs[i].averageText);
        lv_label_set_text_static(orbs[i].minimumMaximum, orbs[i].minimumMaximumText);
    }
}

void serviceHubMirror() {
    constexpr uint32_t writeIntervalMs = 250;
    if (!Blynk.connected() || !hubTokenConfirmed || !hubMirror.pending() ||
        uint32_t(millis() - lastMirrorWriteMs) < writeIntervalMs) return;
    for (size_t i = 0; i < hubDataPinCount; ++i) {
        if (!(hubMirror.pending() & (uint32_t{1} << i))) continue;
        Blynk.virtualWrite(hubDataPins[i], hubMirror.value(i));
        if (!Blynk.connected()) {
            Serial.printf("Failed to write Orb V%u; will retry after reconnect\n",
                          static_cast<unsigned>(hubDataPins[i]));
            return;
        }
        hubMirror.sent(i);
        lastMirrorWriteMs = millis();
        return;
    }
}

void drawTemperatureScale(lv_event_t* event) {
    const OrbDisplay& orb = *static_cast<const OrbDisplay*>(lv_event_get_user_data(event));
    lv_area_t area;
    lv_obj_get_coords(orb.screen, &area);
    const lv_coord_t width = lv_area_get_width(&area);
    const lv_coord_t height = lv_area_get_height(&area);
    const lv_point_t center = {
        static_cast<lv_coord_t>(area.x1 + width / 2),
        static_cast<lv_coord_t>(area.y1 + height / 2)
    };
    const uint16_t radius = (width < height ? width : height) / 2 - 2;
    lv_draw_arc_dsc_t arc;
    lv_draw_arc_dsc_init(&arc);
    arc.width = 13;
    arc.rounded = false;

    constexpr int startAngle = 135;
    constexpr int segmentCount = 8;
    constexpr int sweep = 270;
    const int temperatureRangeF = temperatureScales[currentTemperatureScale].maximum -
                                  temperatureScales[currentTemperatureScale].minimum;
    constexpr int pointerRangeF = 2;
    const int pointerSweep = (pointerRangeF * sweep + temperatureRangeF / 2) /
                             temperatureRangeF;
    const int pointerStart = orb.scaleDegrees - pointerSweep;
    for (int i = 0; i < segmentCount; ++i) {
        const int start = i * sweep / segmentCount;
        const int end = (i + 1) * sweep / segmentCount - 3;
        arc.color = lv_color_hex(0x507927);
        lv_draw_arc(lv_event_get_draw_ctx(event), &arc, &center, radius,
                    startAngle + start, startAngle + end);
        const int activeEnd = pointerStart < end ? pointerStart : end;
        if (activeEnd > start) {
            arc.color = lv_color_hex(0xc8ff00);
            lv_draw_arc(lv_event_get_draw_ctx(event), &arc, &center, radius,
                        startAngle + start, startAngle + activeEnd);
        }
    }
    if (orb.scaleDegrees > pointerStart) {
        arc.color = lv_color_hex(0xff0000);
        lv_draw_arc(lv_event_get_draw_ctx(event), &arc, &center, radius,
                    startAngle + (pointerStart < 0 ? 0 : pointerStart),
                    startAngle + orb.scaleDegrees);
    }
}

lv_obj_t* createLabel(lv_obj_t* screen, const lv_font_t* font, int y, const char* text) {
    lv_obj_t* label = lv_label_create(screen);
    lv_obj_set_width(label, 178);
    lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(label, font, 0);
    lv_label_set_text(label, text);
    lv_obj_align(label, LV_ALIGN_TOP_MID, 0, y);
    return label;
}

void updateTemperatureScale() {
    const TemperatureScale scale = temperatureScales[currentTemperatureScale];
    for (OrbDisplay& orb : orbs) {
        lv_label_set_text_fmt(orb.scaleMinimum, "%d", scale.minimum);
        lv_label_set_text_fmt(orb.scaleMidpoint, "%d", (scale.minimum + scale.maximum) / 2);
        lv_label_set_text_fmt(orb.scaleMaximum, "%d", scale.maximum);
        if (orb.hasTemperature) {
            orb.scaleDegrees = temperatureScaleDegrees(orb.temperatureValue, scale);
        }
        lv_obj_invalidate(orb.screen);
    }
}

bool parseNumber(const char* text, double& value) {
    errno = 0;
    char* end = nullptr;
    value = strtod(text, &end);
    if (end == text || errno == ERANGE || !isfinite(value)) return false;
    while (isspace(static_cast<unsigned char>(*end))) ++end;
    return *end == '\0';
}

void updateReading(uint16_t pin, const char* text, HubConnection connection) {
    const OrbPin mapping = orbPinForVirtualPin(pin);
    if (mapping.field == OrbField::None) return;
    OrbDisplay& orb = orbs[mapping.orb];
    if (mapping.field == OrbField::LastContact) {
        if (mapping.orb == 0) return;
        const NodeStatus status = nodeStatusFromContact(text);
        nodeStatuses[mapping.orb - 1] = status;
        nodeAges[mapping.orb - 1].update(text, time(nullptr));
        setStatusLabel(orb.status, nodeStatusText(effectiveNodeStatus(connection, status)));
        if (status == NodeStatus::Unknown && strcmp(text, "--:--") != 0) {
            Serial.printf("Invalid node contact time on V%u: \"%.64s\"\n",
                          static_cast<unsigned>(pin), text);
        }
        if (*text == '\0') {
            Serial.printf("Empty contact time on V%u\n", static_cast<unsigned>(pin));
            return;
        }
        return;
    }

    double value;
    if (!parseNumber(text, value)) {
        Serial.printf("Invalid numeric value on V%u\n", static_cast<unsigned>(pin));
        return;
    }
    char formatted[32];
    switch (mapping.field) {
    case OrbField::Temperature: {
        snprintf(formatted, sizeof(formatted), "%.1f \xC2\xB0" "F", value);
        lv_label_set_text(orb.temperature, formatted);
        orb.temperatureValue = value;
        orb.hasTemperature = true;
        orb.scaleDegrees = temperatureScaleDegrees(value, temperatureScales[currentTemperatureScale]);
        lv_obj_invalidate(orb.screen);
        break;
    }
    case OrbField::Humidity:
        snprintf(formatted, sizeof(formatted), "%.1f %%", value);
        lv_label_set_text(orb.humidity, formatted);
        break;
    case OrbField::BatteryLevel: {
        if (value < 0 || value > 100 || value != floor(value)) {
            Serial.printf("Invalid battery percentage on V%u\n", static_cast<unsigned>(pin));
            return;
        }
        const int percentage = static_cast<int>(value);
        lv_label_set_text_fmt(orb.battery, "Battery %d%%", percentage);
        lv_obj_set_style_text_color(orb.battery,
                                    isLowBatteryPercentage(percentage) ? lv_color_hex(0xff0000) : lv_color_white(), 0);
        break;
    }
    default:
        break;
    }
}

void initializeDisplays() {
    for (int pin : displayPins) {
        pinMode(pin, OUTPUT);
        digitalWrite(pin, HIGH);
    }

    // Reset is shared, so initialize all controllers together exactly once.
    for (int pin : displayPins) {
        digitalWrite(pin, LOW);
    }
    tft.init();
    tft.setSwapBytes(true);
    for (int pin : displayPins) {
        digitalWrite(pin, HIGH);
    }

    lv_init();
    lv_disp_draw_buf_init(&drawBuffer, drawPixels, nullptr, SCREEN_SIZE * drawBufferLines);
    for (size_t i = 0; i < displayCount; ++i) {
        lv_disp_drv_init(&displayDrivers[i]);
        displayDrivers[i].hor_res = TFT_WIDTH;
        displayDrivers[i].ver_res = TFT_HEIGHT;
        displayDrivers[i].flush_cb = flushDisplay;
        displayDrivers[i].draw_buf = &drawBuffer;
        displayDrivers[i].user_data = &displayPins[i];
        lv_disp_t* display = lv_disp_drv_register(&displayDrivers[i]);
        if (display == nullptr) {
            Serial.printf("Failed to register display %u\n", static_cast<unsigned>(i + 1));
            while (true) delay(1000);
        }

        OrbDisplay& orb = orbs[i];
        orb.screen = lv_disp_get_scr_act(display);
        lv_obj_set_style_bg_color(orb.screen, lv_color_hex(0x244739), 0);
        lv_obj_set_style_text_color(orb.screen, lv_color_white(), 0);
        lv_obj_add_event_cb(orb.screen, drawTemperatureScale, LV_EVENT_DRAW_MAIN, &orb);

        char title[12];
        if (i == 0) {
            snprintf(title, sizeof(title), "Hub");
        } else {
            snprintf(title, sizeof(title), "Node %u", static_cast<unsigned>(i));
        }
        createLabel(orb.screen, &lv_font_montserrat_14, 33, title);
        orb.temperature = createLabel(orb.screen, &lv_font_montserrat_40,
                                      orbDisplayLayout::temperature.y, "--.- \xC2\xB0" "F");
        lv_obj_set_width(orb.temperature, orbDisplayLayout::temperature.width);
        orb.humidity = createLabel(orb.screen, &lv_font_montserrat_28,
                                   orbDisplayLayout::humidity.y, "--.- %");
        lv_obj_set_width(orb.humidity, orbDisplayLayout::humidity.width);
        lv_obj_align(orb.humidity, LV_ALIGN_TOP_MID, 0, orbDisplayLayout::humidity.y);
        orb.average = createLabel(orb.screen, &lv_font_montserrat_10,
                                  orbDisplayLayout::average.y, "Avg\n--.-");
        lv_label_set_long_mode(orb.average, LV_LABEL_LONG_CLIP);
        lv_obj_set_width(orb.average, orbDisplayLayout::average.width);
        lv_obj_align(orb.average, LV_ALIGN_TOP_LEFT, orbDisplayLayout::average.x,
                     orbDisplayLayout::average.y);
        orb.minimumMaximum = createLabel(orb.screen, &lv_font_montserrat_10,
                                         orbDisplayLayout::minimumMaximum.y,
                                         "Min --.-\nMax --.-");
        lv_label_set_long_mode(orb.minimumMaximum, LV_LABEL_LONG_CLIP);
        lv_obj_set_width(orb.minimumMaximum, orbDisplayLayout::minimumMaximum.width);
        lv_obj_align(orb.minimumMaximum, LV_ALIGN_TOP_LEFT,
                     orbDisplayLayout::minimumMaximum.x, orbDisplayLayout::minimumMaximum.y);
        snprintf(orb.averageText, sizeof(orb.averageText), "Avg\n--.-");
        snprintf(orb.minimumMaximumText, sizeof(orb.minimumMaximumText),
                 "Min --.-\nMax --.-");
        lv_label_set_text_static(orb.average, orb.averageText);
        lv_label_set_text_static(orb.minimumMaximum, orb.minimumMaximumText);
        createLabel(orb.screen, &lv_font_montserrat_14,
                    orbDisplayLayout::humidityCaption.y, "HUMIDITY");
        if (i != 0) {
            orb.battery = createLabel(orb.screen, &lv_font_montserrat_14, 154, "Battery --%");
        } else {
            orb.hubConnection = createLabel(orb.screen, &lv_font_montserrat_14, 154,
                                            "Hub: Unknown");
            setHubConnectionLabel(HubConnection::Unknown);
        }
        orb.contact = createLabel(orb.screen, &lv_font_montserrat_14, 172,
                                  i == 0 ? "Updated --:--" : "Age --:--");
        orb.status = createLabel(orb.screen, &lv_font_montserrat_14, 193,
                                 i == 0 ? "Starting..." : "Unknown");
        if (i != 0) setStatusLabel(orb.status, "Unknown");

        orb.scaleMinimum = lv_label_create(orb.screen);
        lv_obj_set_style_text_font(orb.scaleMinimum, &lv_font_montserrat_14, 0);
        lv_label_set_text_fmt(orb.scaleMinimum, "%d", temperatureScales[currentTemperatureScale].minimum);
        lv_obj_align(orb.scaleMinimum, LV_ALIGN_BOTTOM_MID, -55, -18);
        orb.scaleMidpoint = lv_label_create(orb.screen);
        lv_obj_set_style_text_font(orb.scaleMidpoint, &lv_font_montserrat_14, 0);
        lv_label_set_text_fmt(orb.scaleMidpoint, "%d",
                              (temperatureScales[currentTemperatureScale].minimum +
                               temperatureScales[currentTemperatureScale].maximum) / 2);
        lv_obj_align(orb.scaleMidpoint, LV_ALIGN_TOP_MID, 0, 17);
        orb.scaleMaximum = lv_label_create(orb.screen);
        lv_obj_set_style_text_font(orb.scaleMaximum, &lv_font_montserrat_14, 0);
        lv_label_set_text_fmt(orb.scaleMaximum, "%d", temperatureScales[currentTemperatureScale].maximum);
        lv_obj_align(orb.scaleMaximum, LV_ALIGN_BOTTOM_MID, 55, -18);
    }
}

void clearStartupAnimation() {
    for (size_t i = 0; i < displayCount; ++i) {
        if (startupLayers[i]) lv_obj_del(startupLayers[i]);
        startupLayers[i] = nullptr;
        startupImages[i] = nullptr;
    }
    startupAnimationActive = false;
}

void initializeStartupAnimation() {
    const uintptr_t start = reinterpret_cast<uintptr_t>(startupLogoStart);
    const uintptr_t end = reinterpret_cast<uintptr_t>(startupLogoEnd);
    if (end < start || end - start < 4) {
        Serial.println("Invalid startup logo: missing image data");
        return;
    }
    const uint16_t width = startupLogoStart[0] | (uint16_t(startupLogoStart[1]) << 8);
    const uint16_t height = startupLogoStart[2] | (uint16_t(startupLogoStart[3]) << 8);
    const size_t dataSize = end - start - 4;
    if (!width || !height || width > 2047 || height > 2047 ||
        dataSize != 64 + size_t((width + 1) / 2) * height) {
        Serial.println("Invalid startup logo: dimensions or data size");
        return;
    }
    startupLogo.header.cf = LV_IMG_CF_INDEXED_4BIT;
    startupLogo.header.w = width;
    startupLogo.header.h = height;
    startupLogo.data_size = dataSize;
    startupLogo.data = startupLogoStart + 4;

    for (size_t i = 0; i < displayCount; ++i) {
        startupLayers[i] = lv_obj_create(orbs[i].screen);
        if (!startupLayers[i]) {
            Serial.println("Failed to create startup animation layer");
            clearStartupAnimation();
            return;
        }
        lv_obj_set_size(startupLayers[i], TFT_WIDTH, TFT_HEIGHT);
        lv_obj_set_pos(startupLayers[i], 0, 0);
        lv_obj_set_style_pad_all(startupLayers[i], 0, 0);
        lv_obj_set_style_border_width(startupLayers[i], 0, 0);
        lv_obj_set_style_radius(startupLayers[i], 0, 0);
        lv_obj_set_style_bg_color(startupLayers[i], lv_color_black(), 0);
        lv_obj_set_style_bg_opa(startupLayers[i], LV_OPA_COVER, 0);
        lv_obj_clear_flag(startupLayers[i], LV_OBJ_FLAG_SCROLLABLE);
        startupImages[i] = lv_img_create(startupLayers[i]);
        if (!startupImages[i]) {
            Serial.println("Failed to create startup logo");
            clearStartupAnimation();
            return;
        }
        lv_img_set_src(startupImages[i], &startupLogo);
        lv_obj_set_pos(startupImages[i],
                       startupLogoX(0, width, TFT_WIDTH, i, displayCount),
                       (TFT_HEIGHT - int32_t(height)) / 2);
    }
    startupAnimationActive = true;
}

void serviceStartupAnimation() {
    if (!startupAnimationActive) return;
    const uint32_t now = millis();
    if (!startupAnimationStarted) {
        startupAnimationStarted = true;
        startupAnimationStartMs = now;
        startupAnimationFrameMs = now;
        return;
    }
    const uint32_t elapsed = now - startupAnimationStartMs;
    if (elapsed >= startupAnimationDurationMs) {
        clearStartupAnimation();
        return;
    }
    if (uint32_t(now - startupAnimationFrameMs) < 33) return;
    startupAnimationFrameMs = now;
    for (size_t i = 0; i < displayCount; ++i) {
        lv_obj_set_x(startupImages[i],
                     startupLogoX(elapsed, startupLogo.header.w, TFT_WIDTH, i, displayCount));
    }
}

void serviceDisplay() {
    const char* status;
    switch (BlynkEdgent.getState()) {
    case Edgent::MODE_IDLE: status = "Setup timed out"; break;
    case Edgent::MODE_WAIT_CONFIG: status = "Add in Blynk app"; break;
    case Edgent::MODE_CONNECTING_NET: status = "Connecting Wi-Fi"; break;
    case Edgent::MODE_CONNECTING_CLOUD: status = "Connecting Blynk"; break;
    case Edgent::MODE_RUNNING: status = Blynk.connected() ? "Online" : "Connecting Blynk"; break;
    case Edgent::MODE_OTA_UPGRADE: status = "Updating..."; break;
    case Edgent::MODE_RESET_CONFIG: status = "Resetting setup"; break;
    default: status = "Provisioning error"; break;
    }
    Serial.println(status);
    setStatusLabel(orbs[0].status, status);
}

} // namespace

BLYNK_CONNECTED() {
    Serial.println("Blynk connected");
    if (!firmwareVersionSent) {
        Blynk.virtualWrite(V15, BLYNK_FIRMWARE_VERSION);
        if (Blynk.connected()) {
            firmwareVersionSent = true;
            Serial.printf("Firmware version sent on V15: %s\n", BLYNK_FIRMWARE_VERSION);
        } else {
            Serial.println("Firmware version V15 write interrupted; will retry after reconnect");
        }
    }
    hubTokenConfirmed = false;
    Blynk.syncVirtual(V101);
}

BLYNK_WRITE(V101) {
    setHubToken(param.asStr());
}

BLYNK_WRITE_DEFAULT() {}

void setup() {
    Serial.begin(115200);
    Serial.printf("Firmware version: %s\n", BLYNK_FIRMWARE_VERSION);
    logHeap("boot");
    initializeDisplays();
    logHeap("after displays");
    initializeStartupAnimation();
    lv_timer_handler();
    logHeap("animation running");
    while (startupAnimationActive) {
        serviceStartupAnimation();
        lv_timer_handler();
        vTaskDelay(1);
    }
    lv_timer_handler();
    logHeap("after animation");

    leftButtonLog.setup(BUTTON_LEFT_PIN, BUTTON_MODE, false);
    leftButtonLog.attachPress([]() {
        Serial.printf("Left button pressed (GPIO %d)\n", BUTTON_LEFT_PIN);
    });
    middleButton.setup(BUTTON_MIDDLE_PIN, BUTTON_MODE, false);
    middleButton.attachPress([]() {
        Serial.printf("Middle button pressed (GPIO %d)\n", BUTTON_MIDDLE_PIN);
        currentTemperatureScale = nextTemperatureScale(currentTemperatureScale);
        updateTemperatureScale();
        Serial.printf("Temperature scale: %d-%d F\n",
                      temperatureScales[currentTemperatureScale].minimum,
                      temperatureScales[currentTemperatureScale].maximum);
    });
    pinMode(BUTTON_RIGHT_PIN, BUTTON_MODE);
    rightButton.attachPress([]() {
        Serial.printf("Right button pressed (GPIO %d)\n", BUTTON_RIGHT_PIN);
    });
    rightButton.setPressMs(BUTTON_MEDIUM_PRESS_TIME);
    rightButton.attachClick([]() {
        if (hubPollTask) {
            Serial.println("Right button click: polling Hub immediately");
            xTaskNotifyGive(hubPollTask);
        } else {
            Serial.println("Hub poll unavailable: polling task not running");
        }
    });

    if (!validHubServer()) {
        Serial.println("Set a valid HUB_BLYNK_SERVER build flag");
        lv_label_set_text(orbs[0].contact, "Set Hub server");
    } else {
        Serial.println("Waiting for Hub device token on V101");
        lv_label_set_text(orbs[0].contact, "Set Hub token");
        lv_obj_set_style_text_color(orbs[0].contact, lv_color_hex(0xffa500), 0);
        hubResults = xQueueCreate(1, sizeof(HubPollResult));
        if (!hubResults || xTaskCreate(pollHubTask, "HubPoll", hubPollTaskStackBytes, nullptr, 1, &hubPollTask) != pdPASS) {
            Serial.println("Failed to start Hub polling task");
            lv_label_set_text(orbs[0].contact, "Hub poll error");
        }
    }

    if (!String(BLYNK_TEMPLATE_ID).startsWith("TMPL") ||
        strlen(BLYNK_TEMPLATE_NAME) == 0) {
        Serial.println("Set a valid Blynk template ID and name before provisioning.");
        setStatusLabel(orbs[0].status, "Set template ID");
        return;
    }
    BlynkEdgent.setConfigTimeout(10 * 60);
    BlynkEdgent.setConfigSkipLimit(0);
    BlynkEdgent.onStartupConnection(nullptr);
    if (systemCoreDumpSize()) {
        Serial.println("Core dump retained; automatic Edgent upload is disabled");
    }
    interaction.begin();
    BlynkEdgent.onStateChange([]() {
        BLYNK_LOG("State: %s", BlynkEdgent.getStateName());
        logHeap(BlynkEdgent.getStateName());
        interaction.updateIndicator();
        serviceDisplay();
    });
    edgentStarted = BlynkEdgent.begin();
    if (!edgentStarted) {
        Serial.println("Failed to start Blynk Edgent");
        setStatusLabel(orbs[0].status, "Blynk setup error");
        return;
    }
    BlynkEdgent.initConsole(Serial);
}

void loop() {
    constexpr uint32_t lvglIntervalMs = 5;
    constexpr uint32_t idleYieldIntervalMs = 10;
    static uint32_t lastLvglMs = 0;
    static uint32_t lastIdleYieldMs = 0;

    leftButtonLog.tick();
    middleButton.tick();
    rightButton.tick();
    if (edgentStarted) {
        BlynkEdgent.run();
        interaction.run();
        const bool connected = Blynk.connected();
        if (connected != wasBlynkConnected) {
            if (!connected) {
                setNodeStatuses(NodeStatus::Unknown);
            }
            serviceDisplay();
            wasBlynkConnected = connected;
        }
    }
    serviceTime();
    serviceHubResults();
    serviceHubMirror();
    const uint32_t now = millis();
    serviceTemperatureHistory(now);
    if (uint32_t(now - lastLvglMs) >= lvglIntervalMs) {
        lastLvglMs = now;
        lv_timer_handler();
    }
    if (uint32_t(now - lastIdleYieldMs) >= idleYieldIntervalMs) {
        lastIdleYieldMs = now;
        vTaskDelay(1);
    }
}
