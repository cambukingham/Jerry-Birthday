
#include <WiFi.h>
#include <WebServer.h>
#include <LittleFS.h>
#include <ESP32-HUB75-MatrixPanel-I2S-DMA.h>

// WIFI
const char* WIFI_NAME = "PixelPitch";
const char* WIFI_PASSWORD = "PixelBall2026";

// HUB75 PINS
#define R1_PIN 25
#define G1_PIN 26
#define B1_PIN 27
#define R2_PIN 14
#define G2_PIN 12
#define B2_PIN 13

#define A_PIN 23
#define B_PIN 19
#define C_PIN 5
#define D_PIN 17
#define E_PIN -1

#define LAT_PIN 4
#define OE_PIN 15
#define CLK_PIN 16

#define PANEL_RES_X 64
#define PANEL_RES_Y 32
#define PANEL_CHAIN 1

// DISPLAY
MatrixPanel_I2S_DMA* dma_display = nullptr;

uint16_t myBLACK, myWHITE, myGREEN, myGOLD, myCYAN;

uint8_t brightness = 40;
bool displayReady = false;
bool displayEnabled = true;

// FILESYSTEM AND SERVER
bool filesystemReady = false;
bool serverReady = false;

WebServer server(80);

// ANIMATIONS
enum AnimationMode {
  SOCCER,
  BIRTHDAY,
  GOAL,
  CUSTOM_IMAGE
};

AnimationMode currentMode = BIRTHDAY;

// CUSTOM IMAGE: 64 x 32 RGB565
uint8_t uploadedImage[64 * 32 * 2];

bool imageAvailable = false;
size_t uploadOffset = 0;
bool uploadValid = false;

// SOCCER BALL PIXEL ART
const uint8_t soccerBall[14][14] = {
  {0,0,0,0,2,2,2,2,2,2,0,0,0,0},
  {0,0,2,2,1,1,1,1,1,1,2,2,0,0},
  {0,2,1,1,1,2,2,2,2,1,1,1,2,0},
  {0,2,1,2,2,2,2,2,2,2,2,1,2,0},
  {2,1,1,2,2,2,2,2,2,2,2,1,1,2},
  {2,2,1,1,2,2,2,2,2,2,1,1,2,2},
  {2,2,2,1,1,1,2,2,1,1,1,2,2,2},
  {2,2,1,1,1,1,1,1,1,1,1,1,2,2},
  {2,1,1,1,1,2,2,2,2,1,1,1,1,2},
  {2,1,2,2,2,2,2,2,2,2,2,2,1,2},
  {0,2,2,2,1,1,1,1,1,1,2,2,2,0},
  {0,2,1,1,1,1,2,2,1,1,1,1,2,0},
  {0,0,2,2,1,1,2,2,1,1,2,2,0,0},
  {0,0,0,0,2,2,2,2,2,2,0,0,0,0}
};

// ANIMATION PHYSICS
float ballY = 2.0;
float velocityY = 0.0;

const float gravity = 0.25;
const float groundY = 15.0;

unsigned long previousFrame = 0;
const unsigned long FRAME_INTERVAL = 35;

// DRAW SOCCER BALL
void drawSoccerBall(int startX, int startY) {
  for (int y = 0; y < 14; y++) {
    for (int x = 0; x < 14; x++) {

      uint16_t color;

      if (soccerBall[y][x] == 1) {
        color = myWHITE;
      }
      else if (soccerBall[y][x] == 2) {
        color = dma_display->color565(30, 30, 35);
      }
      else {
        continue;
      }

      int px = startX + x;
      int py = startY + y;

      if (px >= 0 && px < 64 && py >= 0 && py < 32) {
        dma_display->drawPixel(px, py, color);
      }
    }
  }
}

// SOCCER ANIMATION
void renderSoccer() {
  dma_display->fillRect(0, 29, 64, 3, myGREEN);

  velocityY += gravity;
  ballY += velocityY;

  if (ballY >= groundY) {
    ballY = groundY;
    velocityY = -2.6;
  }

  drawSoccerBall(3, (int)ballY);
}

// BIRTHDAY ANIMATION
void renderBirthday() {
  dma_display->fillRect(0, 29, 64, 3, myGREEN);

  velocityY += gravity;
  ballY += velocityY;

  if (ballY >= groundY) {
    ballY = groundY;
    velocityY = -2.6;
  }

  drawSoccerBall(3, (int)ballY);

  dma_display->setTextSize(1);
  dma_display->setTextWrap(false);

  dma_display->setTextColor(myGOLD);
  dma_display->setCursor(22, 4);
  dma_display->print("HAPPY");

  dma_display->setTextColor(myCYAN);
  dma_display->setCursor(20, 15);
  dma_display->print("B-DAY!");
}

// GOAL ANIMATION
void renderGoal() {
  dma_display->fillRect(0, 29, 64, 3, myGREEN);

  dma_display->setTextSize(1);
  dma_display->setTextWrap(false);
  dma_display->setTextColor(myGOLD);

  dma_display->setCursor(13, 12);
  dma_display->print("GOOOAL!");

  drawSoccerBall(24, 1);
}

// CUSTOM IMAGE
void renderCustomImage() {
  if (!imageAvailable) {
    dma_display->setTextColor(myWHITE);
    dma_display->setCursor(4, 12);
    dma_display->print("NO IMAGE");
    return;
  }

  for (int y = 0; y < 32; y++) {
    for (int x = 0; x < 64; x++) {

      int index = (y * 64 + x) * 2;

      uint16_t color =
        uploadedImage[index] |
        ((uint16_t)uploadedImage[index + 1] << 8);

      dma_display->drawPixel(x, y, color);
    }
  }
}

// UPDATE DISPLAY
void updateDisplay() {
  if (!displayReady) return;

  if (!displayEnabled) {
    dma_display->clearScreen();
    return;
  }

  dma_display->clearScreen();

  switch (currentMode) {
    case SOCCER:
      renderSoccer();
      break;

    case BIRTHDAY:
      renderBirthday();
      break;

    case GOAL:
      renderGoal();
      break;

    case CUSTOM_IMAGE:
      renderCustomImage();
      break;
  }
}

// SERVE WEBSITE FILES
void sendFile(const char* path, const char* contentType) {
  if (!filesystemReady) {
    server.send(503, "text/plain", "LittleFS unavailable");
    return;
  }

  if (!LittleFS.exists(path)) {
    server.send(404, "text/plain", "File not found");
    return;
  }

  File file = LittleFS.open(path, "r");

  if (!file) {
    server.send(500, "text/plain", "Could not open file");
    return;
  }

  server.streamFile(file, contentType);
  file.close();
}

// STATUS API
void handleStatus() {
  String mode = "birthday";

  if (currentMode == SOCCER) mode = "soccer";
  if (currentMode == BIRTHDAY) mode = "birthday";
  if (currentMode == GOAL) mode = "goal";
  if (currentMode == CUSTOM_IMAGE) mode = "image";

  String json = "{";
  json += "\"mode\":\"" + mode + "\",";
  json += "\"brightness\":" + String(brightness) + ",";
  json += "\"enabled\":";
  json += (displayEnabled ? "true" : "false");
  json += ",";
  json += "\"imageAvailable\":";
  json += (imageAvailable ? "true" : "false");
  json += "}";

  server.send(200, "application/json", json);
}

// ANIMATION API
void handleAnimation() {
  if (!server.hasArg("name")) {
    server.send(400, "text/plain", "Missing animation name");
    return;
  }

  String name = server.arg("name");

  if (name == "soccer") {
    currentMode = SOCCER;
  }
  else if (name == "birthday") {
    currentMode = BIRTHDAY;
  }
  else if (name == "goal") {
    currentMode = GOAL;
  }
  else if (name == "image" && imageAvailable) {
    currentMode = CUSTOM_IMAGE;
  }
  else {
    server.send(400, "text/plain", "Invalid animation");
    return;
  }

  ballY = 2.0;
  velocityY = 0.0;

  server.send(200, "application/json", "{\"success\":true}");
}

// BRIGHTNESS API
void handleBrightness() {
  if (!server.hasArg("value")) {
    server.send(400, "text/plain", "Missing brightness");
    return;
  }

  String input = server.arg("value");

  if (input.length() == 0) {
    server.send(400, "text/plain", "Invalid brightness");
    return;
  }

  for (unsigned int i = 0; i < input.length(); i++) {
    if (!isDigit(input[i])) {
      server.send(400, "text/plain", "Invalid brightness");
      return;
    }
  }

  int value = input.toInt();

  if (value > 255) {
    server.send(400, "text/plain", "Brightness must be 0-255");
    return;
  }

  brightness = (uint8_t)value;

  if (displayReady) {
    dma_display->setBrightness8(brightness);
  }

  server.send(200, "application/json", "{\"success\":true}");
}

// DISPLAY POWER API
void handleDisplayPower() {
  if (!server.hasArg("enabled")) {
    server.send(400, "text/plain", "Missing enabled");
    return;
  }

  String value = server.arg("enabled");

  if (value != "true" && value != "false") {
    server.send(400, "text/plain", "Invalid enabled value");
    return;
  }

  displayEnabled = (value == "true");

  server.send(200, "application/json", "{\"success\":true}");
}

// RESET IMAGE UPLOAD
void resetImageUpload() {
  uploadOffset = 0;
  uploadValid = false;
}

// IMAGE UPLOAD RESPONSE
void handleImageUpload() {
  if (uploadValid && uploadOffset == sizeof(uploadedImage)) {
    imageAvailable = true;
    currentMode = CUSTOM_IMAGE;

    server.send(200, "application/json",
                "{\"success\":true,\"message\":\"Image uploaded\"}");

    Serial.println("Image uploaded successfully!");
  }
  else {
    server.send(400, "application/json",
                "{\"success\":false,\"message\":\"Invalid image size\"}");
    Serial.println("Image upload failed!");
  }

  resetImageUpload();
}

// IMAGE UPLOAD DATA
void handleImageUploadData() {
  HTTPUpload& upload = server.upload();

  if (upload.status == UPLOAD_FILE_START) {
    resetImageUpload();
    uploadValid = true;
    Serial.println("Image upload started...");
  }

  else if (upload.status == UPLOAD_FILE_WRITE) {
    if (uploadValid &&
        uploadOffset + upload.currentSize <= sizeof(uploadedImage)) {

      memcpy(uploadedImage + uploadOffset,
             upload.buf,
             upload.currentSize);

      uploadOffset += upload.currentSize;
    }
    else {
      uploadValid = false;
    }
  }

  else if (upload.status == UPLOAD_FILE_END) {
    if (upload.totalSize != sizeof(uploadedImage)) {
      uploadValid = false;
    }
  }

  else if (upload.status == UPLOAD_FILE_ABORTED) {
    uploadValid = false;
    Serial.println("Image upload aborted!");
  }
}

// WEB SERVER
void setupWebServer() {
  server.on("/", HTTP_GET, []() {
    sendFile("/index.html", "text/html");
  });

  server.on("/style.css", HTTP_GET, []() {
    sendFile("/style.css", "text/css");
  });

  server.on("/script.js", HTTP_GET, []() {
    sendFile("/script.js", "application/javascript");
  });

  server.on("/api/status", HTTP_GET, handleStatus);
  server.on("/api/animation", HTTP_POST, handleAnimation);
  server.on("/api/brightness", HTTP_POST, handleBrightness);
  server.on("/api/display", HTTP_POST, handleDisplayPower);

  server.on("/api/image", HTTP_POST,
            handleImageUpload, handleImageUploadData);

  server.onNotFound([]() {
    server.send(404, "text/plain", "Not found");
  });

  server.begin();
  serverReady = true;

  Serial.println("Web server started!");
}

// WIFI SETUP
void setupWiFi() {
  Serial.println();
  Serial.println("Starting Wi-Fi...");

  WiFi.mode(WIFI_AP);
  WiFi.setSleep(false);

  bool apStarted = WiFi.softAP(
    WIFI_NAME,
    WIFI_PASSWORD,
    1,
    0,
    4
  );

  if (!apStarted) {
    Serial.println("ERROR: Wi-Fi AP failed!");
    return;
  }

  Serial.println("Wi-Fi AP started!");
  Serial.print("Network: ");
  Serial.println(WIFI_NAME);

  Serial.print("IP Address: ");
  Serial.println(WiFi.softAPIP());
}

// LITTLEFS SETUP
void setupFilesystem() {
  Serial.println();
  Serial.println("Mounting LittleFS...");

  filesystemReady = LittleFS.begin(false);

  if (!filesystemReady) {
    Serial.println("WARNING: LittleFS mount failed!");
    Serial.println("Wi-Fi will continue without website files.");
    return;
  }

  Serial.println("LittleFS mounted successfully!");

  File root = LittleFS.open("/");

  if (root) {
    File file = root.openNextFile();

    while (file) {
      Serial.print("Found file: ");
      Serial.println(file.name());
      file.close();
      file = root.openNextFile();
    }

    root.close();
  }
}

// DISPLAY SETUP
void setupDisplay() {
  Serial.println();
  Serial.println("Initializing HUB75 display...");

  HUB75_I2S_CFG::i2s_pins pins = {
    R1_PIN, G1_PIN, B1_PIN,
    R2_PIN, G2_PIN, B2_PIN,
    A_PIN, B_PIN, C_PIN, D_PIN, E_PIN,
    LAT_PIN, OE_PIN, CLK_PIN
  };

  HUB75_I2S_CFG config(
    PANEL_RES_X,
    PANEL_RES_Y,
    PANEL_CHAIN,
    pins
  );

  dma_display = new MatrixPanel_I2S_DMA(config);

  if (dma_display == nullptr) {
    Serial.println("ERROR: Display allocation failed!");
    return;
  }

  if (!dma_display->begin()) {
    Serial.println("ERROR: Display initialization failed!");
    return;
  }

  displayReady = true;

  myBLACK = dma_display->color565(0, 0, 0);
  myWHITE = dma_display->color565(255, 255, 255);
  myGREEN = dma_display->color565(0, 220, 60);
  myGOLD = dma_display->color565(255, 200, 0);
  myCYAN = dma_display->color565(0, 220, 255);

  dma_display->setBrightness8(brightness);
  dma_display->clearScreen();

  Serial.println("HUB75 display initialized!");
}

// MAIN SETUP
void setup() {
  Serial.begin(115200);
  delay(1500);

  Serial.println();
  Serial.println("==============================");
  Serial.println("       PIXELPITCH BOOT");
  Serial.println("==============================");

  // Start Wi-Fi first
  setupWiFi();

  // Mount filesystem
  setupFilesystem();

  // Initialize LED matrix
  setupDisplay();

  // Start webserver
  setupWebServer();

  Serial.println();
  Serial.println("==============================");
  Serial.println("      PIXELPITCH READY");
  Serial.println("==============================");

  Serial.print("Wi-Fi: ");
  Serial.println(WIFI_NAME);

  Serial.print("Website: http://");
  Serial.println(WiFi.softAPIP());

  Serial.print("Display ready: ");
  Serial.println(displayReady ? "YES" : "NO");

  Serial.print("LittleFS ready: ");
  Serial.println(filesystemReady ? "YES" : "NO");
}

// MAIN LOOP
void loop() {
  if (serverReady) {
    server.handleClient();
  }

  unsigned long now = millis();

  if (now - previousFrame >= FRAME_INTERVAL) {
    previousFrame = now;
    updateDisplay();
  }
}
