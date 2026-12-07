#include "WebServerHandler.h"
#include <LittleFS.h>
#include <Update.h>
#include <WiFi.h>

namespace {
// Firmware upload state. One upload at a time; the async server calls the
// chunk handler and the completion handler on the same task.
bool otaStarted = false;
String otaError = "";

void otaFail(const char *stage) {
  otaError = String(stage) + ": " + Update.errorString();
  Serial.println("OTA " + otaError);
}

// Restart from its own task so the HTTP response has time to leave first.
void restartSoon() {
  xTaskCreate(
      [](void *) {
        vTaskDelay(pdMS_TO_TICKS(1500));
        ESP.restart();
      },
      "Restart", 2048, NULL, 1, NULL);
}
} // namespace

WebServerHandler::WebServerHandler(ConfigManager *config,
                                   ZhsunycoMaster *bleCaller,
                                   SchedulingManager *scheduler,
                                   CouncilClient *api)
    : _server(80), _config(config), _ble(bleCaller), _scheduler(scheduler),
      _api(api) {}

void WebServerHandler::begin() {
  if (!LittleFS.begin(true)) {
    Serial.println("An error occurred while mounting LittleFS");
    return;
  }

  _setupRoutes();
  _server.begin();
  Serial.println("Web Server Started");
}

void WebServerHandler::_setupRoutes() {
  // Vendored assets, declared before the catch-all static handler.
  // Both need an explicit content type — ESPAsyncWebServer does not know
  // woff2 — and both are immutable, so they get a long cache rather than
  // being re-fetched from flash on every page load.
  _server.on("/archivo.woff2", HTTP_GET, [](AsyncWebServerRequest *request) {
    AsyncWebServerResponse *res =
        request->beginResponse(LittleFS, "/archivo.woff2", "font/woff2");
    res->addHeader("Cache-Control", "max-age=31536000, immutable");
    request->send(res);
  });

  // Stored gzipped: 375KB of scanner becomes 108KB of flash, and the browser
  // inflates it.
  _server.on("/html5-qrcode.min.js", HTTP_GET,
             [](AsyncWebServerRequest *request) {
               AsyncWebServerResponse *res = request->beginResponse(
                   LittleFS, "/html5-qrcode.min.js.gz", "text/javascript");
               res->addHeader("Content-Encoding", "gzip");
               res->addHeader("Cache-Control", "max-age=31536000, immutable");
               request->send(res);
             });

  // Serve Static Files
  _server.serveStatic("/", LittleFS, "/").setDefaultFile("index.html");
  _server.serveStatic("/update", LittleFS, "/update.html");

  // Silence Favicon
  _server.on("/favicon.ico", HTTP_GET,
             [](AsyncWebServerRequest *request) { request->send(204); });

  // Version API
  _server.on("/api/version", HTTP_GET, [](AsyncWebServerRequest *request) {
    String v = String(__DATE__) + " " + String(__TIME__);
    JsonDocument doc;
    doc["version"] = v;
    String json;
    serializeJson(doc, json);
    request->send(200, "application/json", json);
  });

  // API: Config GET
  _server.on("/api/config", HTTP_GET, [this](AsyncWebServerRequest *request) {
    JsonDocument doc;
    doc["uprn"] = _config->getUPRN();
    doc["propertyName"] = _config->getPropertyName();
    String json;
    serializeJson(doc, json);
    request->send(200, "application/json", json);
  });

  // API: Config POST
  _server.on("/api/config", HTTP_POST, [this](AsyncWebServerRequest *request) {
    if (request->hasParam("uprn", true)) {
      _config->setUPRN(request->getParam("uprn", true)->value());
    }
    if (request->hasParam("propertyName", true)) {
      _config->setPropertyName(
          request->getParam("propertyName", true)->value());
    }
    request->send(200, "text/plain", "OK");
  });

  // API: List Devices (Configured + Status)
  _server.on("/api/devices", HTTP_GET, [this](AsyncWebServerRequest *request) {
    String json = _scheduler->getDeviceStatusJson();
    request->send(200, "application/json", json);
  });

  // API: Update Device Config (Rotation)
  _server.on(
      "/api/device/config", HTTP_POST, [](AsyncWebServerRequest *request) {},
      NULL,
      [this](AsyncWebServerRequest *request, uint8_t *data, size_t len,
             size_t index, size_t total) {
        JsonDocument doc;
        DeserializationError error = deserializeJson(doc, data, len);

        if (error) {
          request->send(400, "text/plain", "Invalid JSON");
          return;
        }

        String mac = doc["mac"];

        if (mac.length() == 0) {
          request->send(400, "text/plain", "Bad Request");
          return;
        }

        // Rotation changes the frame, so it needs a rewrite. A rename does
        // not appear on the tag at all, so it must not wake one.
        bool needsRedraw = false;

        if (doc["rotate"].is<bool>()) {
          _config->setDeviceRotation(mac, doc["rotate"].as<bool>());
          needsRedraw = true;
        }
        if (doc["name"].is<const char *>()) {
          _config->setDeviceName(mac, doc["name"].as<String>());
        }

        if (needsRedraw) _scheduler->requestTriggerDevice(mac);
        request->send(200, "text/plain", "OK");
      });

  // API: Add Device
  _server.on("/api/devices", HTTP_POST, [this](AsyncWebServerRequest *request) {
    if (request->hasParam("mac", true)) {
      String mac = request->getParam("mac", true)->value();
      _config->addDevice(mac);
      _scheduler->requestTriggerDevice(mac);
      request->send(200, "text/plain", "Added");
    } else {
      request->send(400, "text/plain", "Missing mac");
    }
  });

  // API: Remove Device
  _server.on("/api/devices", HTTP_DELETE,
             [this](AsyncWebServerRequest *request) {
               String mac = "";
               if (request->hasParam("mac", true))
                 mac = request->getParam("mac", true)->value();
               else if (request->hasParam("mac"))
                 mac = request->getParam("mac")->value();

               if (mac.length() > 0) {
                 _config->removeDevice(mac);
                 _scheduler->requestRemoveDevice(mac);
                 request->send(200, "text/plain", "Removed");
               } else {
                 request->send(400, "text/plain", "Missing mac");
               }
             });

  // API: BLE Scan
  _server.on("/api/ble/scan", HTTP_GET, [this](AsyncWebServerRequest *request) {
    if (!_ble) {
      request->send(500, "text/plain", "BLE Module Error");
      return;
    }
    std::vector<String> devices = _ble->scanTags(3);
    JsonDocument doc;
    JsonArray arr = doc.to<JsonArray>();
    for (size_t i = 0; i < devices.size(); i++) {
      arr.add(devices[i]);
    }
    String json;
    serializeJson(doc, json);
    request->send(200, "application/json", json);
  });

  // API: Postcode Lookup Proxy
  _server.on("/api/lookup/postcode", HTTP_GET,
             [this](AsyncWebServerRequest *request) {
               if (request->hasParam("postcode")) {
                 String pc = request->getParam("postcode")->value();
                 JsonDocument doc = _api->searchAddress(pc);
                 String json;
                 serializeJson(doc, json);
                 request->send(200, "application/json", json);
               } else {
                 request->send(400, "text/plain", "Missing postcode param");
               }
             });

  // API: Refresh Data (non-blocking, queued for main loop)
  _server.on("/api/refresh", HTTP_POST, [this](AsyncWebServerRequest *request) {
    _scheduler->requestForceUpdate();
    request->send(200, "text/plain", "OK");
  });

  // API: Status (Timestamps + WiFi)
  _server.on("/api/status", HTTP_GET, [this](AsyncWebServerRequest *request) {
    time_t last = _scheduler->getLastUpdateEpoch();

    JsonDocument doc;
    doc["lastUpdate"] = (unsigned long long)last * 1000;
    doc["nextUpdate"] =
        (unsigned long long)_scheduler->getNextScheduledEpoch() * 1000;
    doc["rssi"] = WiFi.RSSI();
    doc["ssid"] = WiFi.SSID();
    // Tag rendering needs ~114KB in three chunks; largestBlock is what
    // actually decides whether it succeeds.
    doc["freeHeap"] = ESP.getFreeHeap();
    doc["largestBlock"] = ESP.getMaxAllocHeap();

    String json;
    serializeJson(doc, json);
    request->send(200, "application/json", json);
  });

  // API: Test Device (non-blocking, queued for main loop)
  _server.on("/api/test", HTTP_POST, [this](AsyncWebServerRequest *request) {
    if (request->hasParam("mac", true)) {
      String mac = request->getParam("mac", true)->value();
      String type = "pattern";
      if (request->hasParam("type", true)) {
        type = request->getParam("type", true)->value();
      }
      _scheduler->requestTestPattern(mac, type);
      request->send(200, "text/plain", "Test Queued");
    } else {
      request->send(400, "text/plain", "Missing mac");
    }
  });

  // API: Firmware update. update.html posts firmware.bin here as multipart
  // form data. The image is written to the spare app partition as it arrives
  // and only becomes the boot image if the whole upload verifies, so a failed
  // or interrupted upload leaves the running firmware in place.
  _server.on(
      "/api/update", HTTP_POST,
      [](AsyncWebServerRequest *request) {
        bool ok = otaStarted && otaError.length() == 0 && !Update.hasError();
        otaStarted = false;

        if (!ok) {
          String why = otaError.length() ? otaError : String("No firmware file received");
          Update.abort();
          request->send(500, "text/plain", "Update failed. " + why +
                                               "\nThe device is still running its previous firmware.");
          return;
        }

        Serial.println("OTA complete, restarting");
        AsyncWebServerResponse *res = request->beginResponse(
            200, "text/html",
            "<!DOCTYPE html><meta charset=\"utf-8\">"
            "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">"
            "<meta http-equiv=\"refresh\" content=\"20;url=/\">"
            "<title>Firmware updated</title>"
            "<body style=\"font-family:system-ui,sans-serif;margin:3rem auto;max-width:28rem;padding:0 1rem\">"
            "<h2>Firmware updated</h2>"
            "<p>The device is restarting. This page returns to the console in 20 seconds.</p>");
        res->addHeader("Connection", "close");
        request->send(res);
        restartSoon();
      },
      [](AsyncWebServerRequest *request, const String &filename, size_t index,
         uint8_t *data, size_t len, bool final) {
        if (index == 0) {
          Serial.printf("OTA start: %s\n", filename.c_str());
          otaStarted = true;
          otaError = "";
          if (Update.isRunning()) Update.abort();
          if (!Update.begin(UPDATE_SIZE_UNKNOWN, U_FLASH)) otaFail("begin");
        }
        if (otaError.length()) return; // already failed; drain the upload

        if (len && Update.write(data, len) != len) {
          otaFail("write");
          return;
        }
        if (final) {
          if (Update.end(true)) {
            Serial.printf("OTA received %u bytes\n", (unsigned)(index + len));
          } else {
            otaFail("verify");
          }
        }
      });

  // API: Schedule Data
  _server.on("/api/schedule", HTTP_GET, [this](AsyncWebServerRequest *request) {
    JsonDocument doc = _scheduler->getLastSchedule();
    String json;
    serializeJson(doc, json);
    request->send(200, "application/json", json);
  });
}
