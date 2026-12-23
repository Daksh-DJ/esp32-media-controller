#include <WiFi.h>
#include <HTTPClient.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <math.h>

const char* ssid = "WIFI_SSID";
const char* password = "WIFI_PASSWORD";
const char* serverUrl = "PYTHON_SERVER_URL";

Adafruit_SSD1306 display(128, 64, &Wire, -1, 400000UL, 100000UL);
uint8_t sharedFrame[1024];
uint8_t localFrame[1024];
bool sharedPlaying = false;
bool hasNewFrame = false;
bool hasEverReceived = false;
int lastHttpCode = 200;
SemaphoreHandle_t frameMutex;

unsigned long lastAnim = 0;
float wavePhase = 0.0f;

void showStatus(const String& line1, const String& line2 = "") {
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, 0);
  display.println(line1);
  if (line2.length() > 0) {
    display.setCursor(0, 20);
    display.println(line2);
  }
  display.display();
}

void fetchTask(void* param) {
  static uint8_t temp[1025];
  for (;;) {
    if (WiFi.status() == WL_CONNECTED) {
      HTTPClient http;
      http.setTimeout(3000);
      http.begin(serverUrl);
      int code = http.GET();

      if (code == HTTP_CODE_OK && http.getSize() == 1025) {
        WiFiClient* stream = http.getStreamPtr();
        size_t totalRead = 0;
        unsigned long start = millis();

        while (totalRead < 1025 && (millis() - start < 2000)) {
          if (stream->available()) {
            totalRead += stream->readBytes(temp + totalRead, 1025 - totalRead);
          } else {
            vTaskDelay(pdMS_TO_TICKS(1));
          }
        }

        if (totalRead == 1025) {
          xSemaphoreTake(frameMutex, portMAX_DELAY);
          memcpy(sharedFrame, temp, 1024);
          sharedPlaying = (temp[1024] == 1);
          hasNewFrame = true;
          hasEverReceived = true;
          lastHttpCode = 200;
          xSemaphoreGive(frameMutex);
        }
      } else {
        xSemaphoreTake(frameMutex, portMAX_DELAY);
        lastHttpCode = code;
        xSemaphoreGive(frameMutex);
      }
      http.end();
    }
    vTaskDelay(pdMS_TO_TICKS(2000));
  }
}

void setup() {
  Serial.begin(115200);
  Wire.begin(21, 22);

  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    while (true) {
      delay(100);
    }
  }

  showStatus("Connecting WiFi...");
  WiFi.begin(ssid, password);

  int dots = 0;
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    dots = (dots + 1) % 4;
    String msg = "Connecting WiFi";
    for (int i = 0; i < dots; i++) msg += ".";
    showStatus(msg);
  }

  showStatus("WiFi OK", WiFi.localIP().toString());
  delay(1000);

  frameMutex = xSemaphoreCreateMutex();
  xTaskCreatePinnedToCore(fetchTask, "FetchTask", 8192, NULL, 1, NULL, 0);
}

void loop() {
  unsigned long now = millis();
  if (now - lastAnim < 30) {
    return;
  }
  lastAnim = now;

  bool needFullRedraw = false;
  bool playing = false;
  bool everReceived = false;
  int httpCode = 200;

  xSemaphoreTake(frameMutex, portMAX_DELAY);
  everReceived = hasEverReceived;
  httpCode = lastHttpCode;
  playing = sharedPlaying;
  if (hasNewFrame) {
    memcpy(localFrame, sharedFrame, 1024);
    hasNewFrame = false;
    needFullRedraw = true;
  }
  xSemaphoreGive(frameMutex);

  if (!everReceived) {
    if (httpCode != 200) {
      showStatus("Server Error", "HTTP: " + String(httpCode));
    }
    return;
  }

  if (needFullRedraw) {
    display.clearDisplay();
    display.drawBitmap(0, 0, localFrame, 128, 64, SSD1306_WHITE);
  }

  display.fillRect(54, 42, 72, 22, SSD1306_BLACK);

  if (playing) {
    for (int i = 0; i < 18; i++) {
      int x = 55 + i * 4;
      float v = fabs(sinf(wavePhase + i * 0.55f) * cosf(wavePhase * 0.45f + i * 0.25f));
      int h = 2 + (int)(v * 18.0f);
      display.fillRect(x, 53 - h / 2, 2, h, SSD1306_WHITE);
    }
    wavePhase += 0.22f;
  } else {
    display.drawFastHLine(55, 53, 70, SSD1306_WHITE);
  }

  display.display();
}