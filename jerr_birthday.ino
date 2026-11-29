// ============================================================
//  PixelPitch - ESP32 + 64x32 HUB75 LED matrix
//  Wi-Fi access point, web UI, built-in animations,
//  custom image upload and GIF library (LittleFS + AnimatedGIF)
//
//  Required libraries (Library Manager):
//    - ESP32-HUB75-MatrixPanel-I2S-DMA
//    - AnimatedGIF by Larry Bank (v2.x)
// ============================================================

#include <WiFi.h>
#include <WebServer.h>
#include <LittleFS.h>
#include <new>
#include <ESP32-HUB75-MatrixPanel-I2S-DMA.h>
#include <AnimatedGIF.h>

// WIFI
const char* WIFI_NAME = "PixelPitch";
const char* WIFI_PASSWORD = "PixelBall2026";

// HUB75 PINS (unchanged)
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

// GIF SETTINGS
const char*  GIF_DIR            = "/gifs";
const char*  GIF_TEMP_PATH      = "/gifs/upload.tmp";
const size_t MAX_GIF_BYTES      = 400UL * 1024UL;  // per file
const uint8_t MAX_GIF_FILES     = 12;
const bool   GIF_CROP_TO_FILL   = false;  // false = fit (letterbox), true = fill (centre crop)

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
  CUSTOM_IMAGE,
  GIF_PLAYER,
  TOWERS,
  PYLON,
  THREE_PHASE,
  PERU_FLAG,
  BACKGROUND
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

// ============================================================
//  GIF PLAYER STATE
// ============================================================
AnimatedGIF* gif = nullptr;          // heap-allocated only while a GIF is playing
File gifFile;                        // file handle used by the AnimatedGIF callbacks
bool gifActive = false;
String currentGifName = "";
uint16_t gifCanvas[PANEL_RES_X * PANEL_RES_Y];   // composed 64x32 frame (RGB565)
int16_t gifRowMap[PANEL_RES_Y];      // destination row -> source row (-1 = none)
int16_t gifColMap[PANEL_RES_X];      // destination column -> source column (-1 = none)
unsigned long gifNextFrameAt = 0;
bool gifBlitPending = false;
uint16_t gifFramesThisLoop = 0;

// GIF UPLOAD STATE
File gifUploadFile;
bool gifUploadOk = false;
size_t gifUploadSize = 0;
String gifUploadName = "";
String gifUploadError = "No file received";
int gifUploadStatusCode = 400;

// ============================================================
//  GIF HELPERS
// ============================================================

bool isValidGifName(const String& name) {
  if (name.length() < 5 || name.length() > 28) return false;
  if (!name.endsWith(".gif")) return false;

  for (unsigned int i = 0; i < name.length() - 4; i++) {
    char c = name[i];
    if (!(isAlphaNumeric(c) || c == '_' || c == '-')) return false;
  }
  return true;
}

String sanitizeGifName(String raw) {
  int slash = raw.lastIndexOf('/');
  int backslash = raw.lastIndexOf('\\');
  if (backslash > slash) slash = backslash;
  if (slash >= 0) raw = raw.substring(slash + 1);

  String lower = raw;
  lower.toLowerCase();
  if (lower.endsWith(".gif")) raw.remove(raw.length() - 4);

  String out;
  for (unsigned int i = 0; i < raw.length() && out.length() < 24; i++) {
    char c = raw[i];
    if (isAlphaNumeric(c) || c == '_' || c == '-') out += c;
    else if (c == ' ' || c == '.') out += '_';
  }

  if (out.length() == 0) out = "anim";
  return out + ".gif";
}

String gifPath(const String& name) {
  return String(GIF_DIR) + "/" + name;
}

uint8_t countGifs() {
  uint8_t count = 0;
  File dir = LittleFS.open(GIF_DIR);

  if (dir && dir.isDirectory()) {
    File f = dir.openNextFile();
    while (f) {
      String n = f.name();
      int s = n.lastIndexOf('/');
      if (s >= 0) n = n.substring(s + 1);
      if (!f.isDirectory() && isValidGifName(n)) count++;
      f.close();
      f = dir.openNextFile();
    }
    dir.close();
  }
  return count;
}

// ---- AnimatedGIF file callbacks (LittleFS) ----

void* gifOpenCallback(const char* filename, int32_t* pFileSize) {
  gifFile = LittleFS.open(filename, "r");
  if (!gifFile) return nullptr;
  *pFileSize = (int32_t)gifFile.size();
  return (void*)&gifFile;
}

void gifCloseCallback(void* pHandle) {
  File* f = (File*)pHandle;
  if (f) f->close();
}

int32_t gifReadCallback(GIFFILE* pFile, uint8_t* pBuf, int32_t iLen) {
  File* f = (File*)pFile->fHandle;
  int32_t iBytesRead = iLen;

  if ((pFile->iSize - pFile->iPos) < iLen) {
    iBytesRead = pFile->iSize - pFile->iPos - 1;  // library-recommended workaround
  }
  if (iBytesRead <= 0) return 0;

  iBytesRead = (int32_t)f->read(pBuf, iBytesRead);
  pFile->iPos = (int32_t)f->position();
  return iBytesRead;
}

int32_t gifSeekCallback(GIFFILE* pFile, int32_t iPosition) {
  File* f = (File*)pFile->fHandle;
  f->seek(iPosition);
  pFile->iPos = (int32_t)f->position();
  return pFile->iPos;
}

// ---- Scaling maps: source GIF pixel for every panel pixel ----

void buildGifScaleMaps(int w, int h) {
  float sx = (float)PANEL_RES_X / w;
  float sy = (float)PANEL_RES_Y / h;
  float scale;

  if (GIF_CROP_TO_FILL) scale = (sx > sy) ? sx : sy;
  else                  scale = (sx < sy) ? sx : sy;

  float offX = (PANEL_RES_X - w * scale) / 2.0f;
  float offY = (PANEL_RES_Y - h * scale) / 2.0f;

  for (int dx = 0; dx < PANEL_RES_X; dx++) {
    int s = (int)floorf((dx + 0.5f - offX) / scale);
    gifColMap[dx] = (s >= 0 && s < w) ? s : -1;
  }

  for (int dy = 0; dy < PANEL_RES_Y; dy++) {
    int s = (int)floorf((dy + 0.5f - offY) / scale);
    gifRowMap[dy] = (s >= 0 && s < h) ? s : -1;
  }
}

void clearGifCanvas() {
  memset(gifCanvas, 0, sizeof(gifCanvas));
}

void blitGifCanvas() {
  for (int y = 0; y < PANEL_RES_Y; y++) {
    for (int x = 0; x < PANEL_RES_X; x++) {
      dma_display->drawPixel(x, y, gifCanvas[y * PANEL_RES_X + x]);
    }
  }

  dma_display->flipDMABuffer();
}

// ---- Called by AnimatedGIF once per decoded scanline ----

void gifDrawCallback(GIFDRAW* p) {
  int srcY = p->iY + p->y;
  if (srcY < 0) return;

  uint8_t* s = p->pPixels;
  const uint16_t* palette = p->pPalette;
  const int lineWidth = p->iWidth;
  const int lineX = p->iX;
  const uint8_t transparent = p->ucTransparent;
  bool hasTransparency = p->ucHasTransparency;

  if (p->ucDisposalMethod == 2) {
    // Restore-to-background: draw transparent pixels as background colour
    for (int i = 0; i < lineWidth; i++) {
      if (s[i] == transparent) s[i] = p->ucBackground;
    }
    hasTransparency = false;
  }

  for (int dy = 0; dy < PANEL_RES_Y; dy++) {
    if (gifRowMap[dy] != srcY) continue;

    uint16_t* row = &gifCanvas[dy * PANEL_RES_X];

    for (int dx = 0; dx < PANEL_RES_X; dx++) {
      int sx = gifColMap[dx];
      if (sx < 0) continue;

      int i = sx - lineX;
      if (i < 0 || i >= lineWidth) continue;

      uint8_t index = s[i];
      if (hasTransparency && index == transparent) continue;

      row[dx] = palette[index];
    }
  }
}

void stopGif() {
  if (gif) {
    gif->close();
    delete gif;
    gif = nullptr;
  }
  if (gifFile) gifFile.close();
  gifActive = false;
}

bool startGif() {
  stopGif();

  if (!filesystemReady || currentGifName.length() == 0) return false;

  String path = gifPath(currentGifName);
  if (!LittleFS.exists(path)) return false;

  if (ESP.getMaxAllocHeap() < sizeof(AnimatedGIF) + 4096) {
    Serial.println("GIF: not enough free heap");
    return false;
  }

  gif = new (std::nothrow) AnimatedGIF();
  if (!gif) return false;

  gif->begin(GIF_PALETTE_RGB565_LE);

  if (!gif->open(path.c_str(),
                 gifOpenCallback,
                 gifCloseCallback,
                 gifReadCallback,
                 gifSeekCallback,
                 gifDrawCallback)) {
    Serial.print("GIF: open failed, error ");
    Serial.println(gif->getLastError());
    stopGif();
    return false;
  }

  int w = gif->getCanvasWidth();
  int h = gif->getCanvasHeight();

  if (w <= 0 || h <= 0) {
    stopGif();
    return false;
  }

  buildGifScaleMaps(w, h);
  clearGifCanvas();

  gifFramesThisLoop = 0;
  gifBlitPending = false;
  gifActive = true;
  gifNextFrameAt = millis();

  Serial.print("GIF: playing ");
  Serial.print(currentGifName);
  Serial.print(" (");
  Serial.print(w);
  Serial.print("x");
  Serial.print(h);
  Serial.println(")");

  return true;
}

// Non-blocking GIF service: decodes at most ONE frame per call and only
// when that frame is due, so server.handleClient() keeps running.
void serviceGif(unsigned long now) {
  if (!displayReady) return;

  if (!displayEnabled) {
    if (now - previousFrame >= FRAME_INTERVAL) {
      previousFrame = now;
      dma_display->clearScreen();
      dma_display->flipDMABuffer();
      gifBlitPending = true;
    }
    return;
  }

  if (!gifActive) {
    if (!startGif()) {
      Serial.println("GIF: could not start, falling back to birthday");
      currentMode = BIRTHDAY;
      ballY = 2.0;
      velocityY = 0.0;
      return;
    }
  }

  if (gifBlitPending) {
    blitGifCanvas();
    gifBlitPending = false;
  }

  if ((long)(now - gifNextFrameAt) < 0) return;

  int delayMs = 0;
  unsigned long frameStart = millis();
  int rc = gif->playFrame(false, &delayMs);
  int err = (rc > 0) ? GIF_SUCCESS : gif->getLastError();

  if (rc > 0 || err == GIF_SUCCESS) {
    gifFramesThisLoop++;
    blitGifCanvas();
  }

  if (delayMs <= 10) delayMs = 100;   // browsers treat tiny delays as 100 ms
  if (delayMs > 10000) delayMs = 10000;

  if (rc <= 0) {
    if ((err == GIF_SUCCESS || err == GIF_EMPTY_FRAME) && gifFramesThisLoop > 0) {
      if (gifFramesThisLoop == 1) delayMs = 1000;  // single-frame GIF: don't re-decode constantly
      gif->reset();
      gifFramesThisLoop = 0;
      clearGifCanvas();
    }
    else {
      Serial.print("GIF: decode error ");
      Serial.println(err);
      stopGif();
      currentMode = BIRTHDAY;
      ballY = 2.0;
      velocityY = 0.0;
      return;
    }
  }

  gifNextFrameAt = frameStart + delayMs;
}

// ============================================================
//  BUILT-IN ANIMATIONS
// ============================================================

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

// ============================================================
//  POWER-GRID SCENES, PERU FLAG AND DYNAMIC BACKGROUNDS
// ============================================================

// Background styles (plain constants; kept out of function signatures on purpose)
enum { BG_PLASMA, BG_WAVES, BG_RIPPLES, BG_AURORA, BG_SWIRL, BG_SWEEP, BG_COUNT };

const char* const BG_NAMES[BG_COUNT] = {
  "plasma", "waves", "ripples", "aurora", "swirl", "sweep"
};

uint8_t bgStyle = BG_PLASMA;
uint8_t bgColors[3][3] = { {255, 94, 58}, {255, 42, 138}, {91, 44, 255} };
uint8_t bgSpeed = 5;                       // 1 (calm) .. 10 (fast)

uint8_t  sin8Table[256];                   // 0..255 sine, one full period
uint8_t  bgDist[PANEL_RES_X * PANEL_RES_Y];   // distance from centre
uint8_t  bgAngle[PANEL_RES_X * PANEL_RES_Y];  // angle around centre
uint8_t  palR[256], palG[256], palB[256];
uint16_t bgPalette[256];                   // looping gradient: c1 -> c2 -> c3 -> c1

uint16_t colSteel, colSteelDim, colInsulator, colWire, colWireDim;
uint16_t colGround, colWarn, colAxis;
uint16_t colPulse[3];
uint16_t colPhase[3];

inline void plot(int x, int y, uint16_t c) {
  if (x >= 0 && x < PANEL_RES_X && y >= 0 && y < PANEL_RES_Y) {
    dma_display->drawPixel(x, y, c);
  }
}

inline uint16_t scale565(uint8_t r, uint8_t g, uint8_t b, uint8_t f) {
  return dma_display->color565((r * f) >> 8, (g * f) >> 8, (b * f) >> 8);
}

// Self-clipping line helpers (so off-screen towers can never write out of bounds)
void safeHLine(int x, int y, int w, uint16_t c) {
  for (int i = 0; i < w; i++) plot(x + i, y, c);
}

void safeVLine(int x, int y, int h, uint16_t c) {
  for (int i = 0; i < h; i++) plot(x, y + i, c);
}

void safeLine(int x0, int y0, int x1, int y1, uint16_t c) {
  int dx = abs(x1 - x0), sx = (x0 < x1) ? 1 : -1;
  int dy = -abs(y1 - y0), sy = (y0 < y1) ? 1 : -1;
  int err = dx + dy;

  while (true) {
    plot(x0, y0, c);
    if (x0 == x1 && y0 == y1) break;

    int e2 = 2 * err;
    if (e2 >= dy) { err += dy; x0 += sx; }
    if (e2 <= dx) { err += dx; y0 += sy; }
  }
}

void buildBgPalette() {
  for (int i = 0; i < 256; i++) {
    int seg = (i * 3) / 256;           // 0..2
    int pos = (i * 3) - seg * 256;     // 0..255 inside the segment
    const uint8_t* a = bgColors[seg];
    const uint8_t* b = bgColors[(seg + 1) % 3];

    palR[i] = (uint8_t)((int)a[0] + (((int)b[0] - (int)a[0]) * pos) / 256);
    palG[i] = (uint8_t)((int)a[1] + (((int)b[1] - (int)a[1]) * pos) / 256);
    palB[i] = (uint8_t)((int)a[2] + (((int)b[2] - (int)a[2]) * pos) / 256);

    bgPalette[i] = dma_display->color565(palR[i], palG[i], palB[i]);
  }
}

void initScenes() {
  colSteel     = dma_display->color565(150, 162, 180);
  colSteelDim  = dma_display->color565(45, 52, 66);
  colInsulator = dma_display->color565(210, 225, 235);
  colWire      = dma_display->color565(110, 122, 140);
  colWireDim   = dma_display->color565(40, 46, 58);
  colGround    = dma_display->color565(14, 26, 18);
  colWarn      = dma_display->color565(255, 30, 30);
  colAxis      = dma_display->color565(45, 45, 60);

  colPulse[0] = dma_display->color565(255, 255, 210);
  colPulse[1] = dma_display->color565(220, 170, 40);
  colPulse[2] = dma_display->color565(90, 60, 10);

  colPhase[0] = dma_display->color565(255, 70, 70);
  colPhase[1] = dma_display->color565(255, 210, 0);
  colPhase[2] = dma_display->color565(60, 150, 255);

  for (int i = 0; i < 256; i++) {
    sin8Table[i] = (uint8_t)(128.0f + 127.0f * sinf(i * 6.2831853f / 256.0f));
  }

  for (int y = 0; y < PANEL_RES_Y; y++) {
    for (int x = 0; x < PANEL_RES_X; x++) {
      float dx = x - 31.5f;
      float dy = y - 15.5f;

      float d = sqrtf(dx * dx + dy * dy) * 6.0f;
      bgDist[y * PANEL_RES_X + x] = (d > 255.0f) ? 255 : (uint8_t)d;

      float a = atan2f(dy, dx) + 3.14159265f;           // 0 .. 2*pi
      int ai = (int)(a * (256.0f / 6.2831853f)) & 255;
      bgAngle[y * PANEL_RES_X + x] = (uint8_t)ai;
    }
  }

  buildBgPalette();
}

// ---------- transmission-tower drawing helpers ----------

int legXLeft(int cx, int topY, int baseY, int halfBase, int y) {
  return cx - 1 - ((y - topY) * (halfBase - 1)) / (baseY - topY);
}

int legXRight(int cx, int topY, int baseY, int halfBase, int y) {
  return cx + 1 + ((y - topY) * (halfBase - 1)) / (baseY - topY);
}

// Two legs, horizontal bars and X-bracing between the listed heights
void drawLattice(int cx, int topY, int baseY, int halfBase,
                 const int* ys, int n, uint16_t col) {
  safeLine(cx - 1, topY,
                        legXLeft(cx, topY, baseY, halfBase, baseY), baseY, col);
  safeLine(cx + 1, topY,
                        legXRight(cx, topY, baseY, halfBase, baseY), baseY, col);

  for (int i = 0; i < n; i++) {
    int y  = ys[i];
    int lx = legXLeft(cx, topY, baseY, halfBase, y);
    int rx = legXRight(cx, topY, baseY, halfBase, y);

    safeLine(lx, y, rx, y, col);

    if (i + 1 < n) {
      int y2  = ys[i + 1];
      int lx2 = legXLeft(cx, topY, baseY, halfBase, y2);
      int rx2 = legXRight(cx, topY, baseY, halfBase, y2);

      safeLine(lx, y, rx2, y2, col);
      safeLine(rx, y, lx2, y2, col);
    }
  }
}

void drawSmallTower(int cx, int topY, int baseY, int halfBase,
                    int a1, int hw1, int a2, int hw2,
                    const int* ys, int n, uint16_t col) {
  drawLattice(cx, topY, baseY, halfBase, ys, n, col);

  safeHLine(cx - hw1, a1, hw1 * 2 + 1, col);
  safeHLine(cx - hw2, a2, hw2 * 2 + 1, col);

  plot(cx - hw1, a1 + 1, colInsulator);
  plot(cx + hw1, a1 + 1, colInsulator);
  plot(cx - hw2, a2 + 1, colInsulator);
  plot(cx + hw2, a2 + 1, colInsulator);
}

// A sagging conductor between two points; u runs 0..1 along it
void spanPoint(int xa, int ya, int xb, int yb, int sag, float u, int& x, int& y) {
  x = xa + (int)((xb - xa) * u + 0.5f);
  y = ya + (int)((yb - ya) * u + sag * 4.0f * u * (1.0f - u) + 0.5f);
}

void drawSpan(int xa, int ya, int xb, int yb, int sag, uint16_t col) {
  int len = abs(xb - xa);
  if (len < 1) return;

  for (int i = 0; i <= len; i++) {
    int x, y;
    spanPoint(xa, ya, xb, yb, sag, (float)i / len, x, y);
    plot(x, y, col);
  }
}

// Bright head with a fading tail, travelling from a towards b
void drawSpanPulse(int xa, int ya, int xb, int yb, int sag, float u) {
  for (int k = 0; k < 3; k++) {
    float uu = u - k * 0.07f;
    if (uu < 0.0f) continue;

    int x, y;
    spanPoint(xa, ya, xb, yb, sag, uu, x, y);
    plot(x, y, colPulse[k]);
  }
}

void drawStars(unsigned long now) {
  static const uint8_t stars[][2] = {
    {3,2},{10,6},{15,1},{50,2},{57,7},{61,1},{5,13},{58,14},{47,5},{12,10}
  };

  for (uint8_t i = 0; i < sizeof(stars) / sizeof(stars[0]); i++) {
    uint8_t phase = ((now / 350) + i * 3) & 3;
    uint8_t b = 35 + phase * 30;
    plot(stars[i][0], stars[i][1], dma_display->color565(b, b, b + 25));
  }
}

// Conductor leaving a big pylon arm and drooping toward the screen edge
void conductorPoint(int tipX, int y0, int dir, float d, int& x, int& y) {
  x = tipX + dir * (int)(d + 0.5f);
  y = y0 + (int)((d * d) / 160.0f + 0.5f);
}

// SCENE: one large lattice pylon with energy pulses on its conductors
void renderPylon() {
  unsigned long now = millis();

  drawStars(now);
  dma_display->fillRect(0, 29, PANEL_RES_X, 3, colGround);

  const int cx = 32, topY = 3, baseY = 29, halfBase = 9;
  const int armY[3]  = { 8, 14, 20 };
  const int armHw[3] = { 11, 14, 11 };
  static const int ys[5] = { 3, 8, 14, 20, 29 };

  drawLattice(cx, topY, baseY, halfBase, ys, 5, colSteel);

  // overhead ground wires
  safeLine(cx - 1, topY, 0, 6, colWireDim);
  safeLine(cx + 1, topY, 63, 6, colWireDim);

  // aircraft warning light
  if ((now / 600) & 1) plot(cx, topY - 1, colWarn);

  float base = fmodf(now * 0.0007f, 1.0f);

  for (int a = 0; a < 3; a++) {
    int y0 = armY[a] + 3;
    float u = fmodf(base + a * 0.33f, 1.0f);

    safeHLine(cx - armHw[a], armY[a], armHw[a] * 2 + 1, colSteel);

    for (int side = 0; side < 2; side++) {
      int dir  = (side == 0) ? -1 : 1;
      int tipX = cx + dir * armHw[a];
      int dMax = (dir < 0) ? tipX : (PANEL_RES_X - 1 - tipX);

      safeVLine(tipX, armY[a] + 1, 2, colInsulator);

      // conductor
      for (int d = 0; d <= dMax; d++) {
        int x, y;
        conductorPoint(tipX, y0, dir, (float)d, x, y);
        plot(x, y, colWire);
      }

      // pulses: flow left -> right through the tower
      for (int k = 0; k < 3; k++) {
        float d;
        if (dir > 0) d = u * dMax - k * 1.3f;          // moving away
        else         d = (1.0f - u) * dMax + k * 1.3f; // moving toward

        if (d < 0.0f || d > dMax) continue;

        int x, y;
        conductorPoint(tipX, y0, dir, d, x, y);
        plot(x, y, colPulse[k]);
      }
    }
  }
}

// SCENE: a line of towers drifting past, with a distant row behind
void renderTowers() {
  unsigned long now = millis();

  static const int farYs[4]  = { 19, 21, 24, 29 };
  static const int nearYs[5] = { 9, 12, 18, 24, 31 };

  dma_display->fillRect(0, 29, PANEL_RES_X, 3, colGround);

  // far row: small, dim, slow
  const int farSpacing = 15;
  float farOff = fmodf(now * 0.003f, (float)farSpacing);

  for (int k = -1; k <= 5; k++) {
    int cx = (int)(k * farSpacing - farOff + 0.5f) + 4;
    int nx = (int)((k + 1) * farSpacing - farOff + 0.5f) + 4;

    drawSmallTower(cx, 19, 29, 4, 21, 3, 24, 4, farYs, 4, colSteelDim);
    drawSpan(cx + 3, 22, nx - 3, 22, 1, colWireDim);
    drawSpan(cx + 4, 25, nx - 4, 25, 1, colWireDim);
  }

  // near row: large, bright, with pulses on the conductors
  const int spacing = 27;
  float off = fmodf(now * 0.008f, (float)spacing);
  float pu = fmodf(now * 0.0007f, 1.0f);

  for (int k = -1; k <= 3; k++) {
    int cx = (int)(k * spacing - off + 0.5f) + 10;
    int nx = (int)((k + 1) * spacing - off + 0.5f) + 10;

    drawSmallTower(cx, 9, 31, 7, 12, 5, 18, 8, nearYs, 5, colSteel);

    drawSpan(cx + 5, 14, nx - 5, 14, 3, colWire);
    drawSpan(cx + 8, 20, nx - 8, 20, 3, colWire);

    drawSpanPulse(cx + 5, 14, nx - 5, 14, 3, pu);
    drawSpanPulse(cx + 8, 20, nx - 8, 20, 3, fmodf(pu + 0.5f, 1.0f));
  }
}

// SCENE: balanced three-phase sine waves (120 degrees apart)
void renderThreePhase() {
  float t = millis() * 0.004f;

  safeHLine(0, 16, PANEL_RES_X, colAxis);

  int prev[3] = { -1, -1, -1 };

  for (int x = 0; x < PANEL_RES_X; x++) {
    for (int k = 0; k < 3; k++) {
      float phase = x * 0.2f - t - k * 2.0944f;
      int y = (int)(15.5f + 12.0f * sinf(phase) + 0.5f);

      int y0 = (prev[k] < 0) ? y : ((prev[k] < y) ? prev[k] : y);
      int h  = (prev[k] < 0) ? 1 : (abs(prev[k] - y) + 1);

      safeVLine(x, y0, h, colPhase[k]);
      prev[k] = y;
    }
  }
}

// SCENE: Peru flag (red-white-red) with a gentle idle ripple and small emblem
const uint8_t peruEmblem[13][11] = {
  {0,0,0,0,5,5,5,0,0,0,0},
  {0,0,0,5,5,5,5,5,0,0,0},
  {1,5,5,5,5,5,5,5,5,5,1},
  {1,5,2,2,2,3,3,3,3,5,1},
  {1,5,2,2,2,3,6,3,3,5,1},
  {1,5,2,2,2,3,6,3,3,5,1},
  {1,5,2,2,2,3,3,3,3,5,1},
  {1,5,4,4,4,4,4,4,4,5,1},
  {1,5,4,4,5,5,4,4,4,5,1},
  {0,1,5,4,5,4,4,4,5,1,0},
  {0,0,1,5,4,4,4,5,1,0,0},
  {0,0,0,1,5,5,5,1,0,0,0},
  {0,0,0,0,1,1,1,0,0,0,0}
};

void renderPeruFlag() {
  unsigned long now = millis();
  uint8_t shade[PANEL_RES_X];

  for (int x = 0; x < PANEL_RES_X; x++) {
    float w = 0.86f + 0.14f * sinf(x * 0.22f - now * 0.0016f);
    shade[x] = (uint8_t)(w * 255.0f);

    bool white = (x >= 16 && x < 48);
    uint16_t c = white ? scale565(255, 255, 255, shade[x])
                       : scale565(220, 10, 25, shade[x]);

    safeVLine(x, 0, PANEL_RES_Y, c);
  }

  const int x0 = 27, y0 = 9;

  for (int ey = 0; ey < 13; ey++) {
    for (int ex = 0; ex < 11; ex++) {
      uint8_t code = peruEmblem[ey][ex];
      if (code == 0) continue;

      uint8_t r, g, b;
      switch (code) {
        case 1:  r = 0;   g = 140; b = 50;  break;   // laurel
        case 2:  r = 110; g = 190; b = 255; break;   // sky blue field
        case 3:  r = 255; g = 255; b = 255; break;   // white field
        case 4:  r = 200; g = 20;  b = 30;  break;   // red field
        case 5:  r = 255; g = 190; b = 0;   break;   // gold
        default: r = 0;   g = 110; b = 40;  break;   // tree
      }

      plot(x0 + ex, y0 + ey, scale565(r, g, b, shade[x0 + ex]));
    }
  }
}

// SCENE: full-screen dynamic background (palette-driven, integer maths)
void renderBackground() {
  static uint32_t frames = 0, usTotal = 0;
  uint32_t started = micros();

  int ti = (int)((millis() * (uint32_t)bgSpeed) >> 6);

  int ang = (ti >> 2) & 255;
  int cs = (int)sin8Table[(ang + 64) & 255] - 128;
  int sn = (int)sin8Table[ang & 255] - 128;

  for (int y = 0; y < PANEL_RES_Y; y++) {
    for (int x = 0; x < PANEL_RES_X; x++) {
      int i = y * PANEL_RES_X + x;
      int idx = 0;

      switch (bgStyle) {

        case BG_PLASMA: {
          int v1 = sin8Table[(x * 5 + ti) & 255];
          int v2 = sin8Table[(y * 8 - (ti >> 1)) & 255];
          int v3 = sin8Table[((x + y) * 4 + (ti >> 1)) & 255];
          int v4 = sin8Table[((int)bgDist[i] * 2 - ti) & 255];
          idx = ((v1 + v2 + v3 + v4) >> 1) + (ti >> 1);
          break;
        }

        case BG_WAVES:
          idx = x * 3 + y * 2
              + (sin8Table[(y * 9 + ti) & 255] >> 2)
              + (sin8Table[(x * 7 - ti) & 255] >> 3)
              + ti;
          break;

        case BG_RIPPLES:
          idx = sin8Table[((int)bgDist[i] * 3 - ti * 2) & 255] + (ti >> 1);
          break;

        case BG_AURORA: {
          int ph = sin8Table[(x * 5 + ti) & 255] + sin8Table[(x * 3 - (ti >> 1)) & 255];
          int b  = sin8Table[(y * 7 + (ph >> 1) + ti) & 255];
          int v  = (b * b) >> 8;
          int k  = ((ph >> 1) + y * 3 + (ti >> 1)) & 255;

          dma_display->drawPixel(x, y, scale565(palR[k], palG[k], palB[k], v));
          continue;
        }

        case BG_SWIRL:
          idx = (int)bgAngle[i] * 2 + (int)bgDist[i] - ti;
          break;

        case BG_SWEEP:
          idx = (((x - 32) * cs + (y - 16) * sn) >> 5) + (ti >> 1);
          break;
      }

      dma_display->drawPixel(x, y, bgPalette[idx & 255]);
    }
  }

  usTotal += micros() - started;
  if (++frames >= 150) {
    Serial.printf("Background render: %lu us/frame (avg of %lu frames)\n",
                  (unsigned long)(usTotal / frames), (unsigned long)frames);
    frames = 0;
    usTotal = 0;
  }
}

bool bgStyleFromName(const String& name, uint8_t& out) {
  for (uint8_t i = 0; i < BG_COUNT; i++) {
    if (name == BG_NAMES[i]) {
      out = i;
      return true;
    }
  }
  return false;
}

bool parseHexColor(const String& s, uint8_t* rgb) {
  if (s.length() != 6) return false;

  for (int i = 0; i < 6; i++) {
    if (!isxdigit(s[i])) return false;
  }

  long v = strtol(s.c_str(), nullptr, 16);
  rgb[0] = (v >> 16) & 255;
  rgb[1] = (v >> 8) & 255;
  rgb[2] = v & 255;
  return true;
}

// UPDATE DISPLAY (built-in modes; GIF mode is handled by serviceGif)
void updateDisplay() {
  if (!displayReady) return;

  if (!displayEnabled) {
    dma_display->clearScreen();
    dma_display->flipDMABuffer();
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

    case TOWERS:
      renderTowers();
      break;

    case PYLON:
      renderPylon();
      break;

    case THREE_PHASE:
      renderThreePhase();
      break;

    case PERU_FLAG:
      renderPeruFlag();
      break;

    case BACKGROUND:
      renderBackground();
      break;

    case GIF_PLAYER:
      break;
  }

  dma_display->flipDMABuffer();
}

// ============================================================
//  WEB SERVER HANDLERS
// ============================================================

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
  if (currentMode == GIF_PLAYER) mode = "gif";
  if (currentMode == TOWERS) mode = "towers";
  if (currentMode == PYLON) mode = "pylon";
  if (currentMode == THREE_PHASE) mode = "phases";
  if (currentMode == PERU_FLAG) mode = "peru";
  if (currentMode == BACKGROUND) mode = "background";

  String json = "{";
  json += "\"mode\":\"" + mode + "\",";
  json += "\"brightness\":" + String(brightness) + ",";
  json += "\"enabled\":";
  json += (displayEnabled ? "true" : "false");
  json += ",";
  json += "\"imageAvailable\":";
  json += (imageAvailable ? "true" : "false");
  json += ",";
  json += "\"gif\":\"";
  json += (currentMode == GIF_PLAYER ? currentGifName : String(""));
  json += "\"";

  json += ",\"bg\":{\"style\":\"";
  json += BG_NAMES[bgStyle];
  json += "\",\"colors\":[";

  for (int i = 0; i < 3; i++) {
    char hex[7];
    snprintf(hex, sizeof(hex), "%02x%02x%02x",
             bgColors[i][0], bgColors[i][1], bgColors[i][2]);
    if (i > 0) json += ",";
    json += "\"";
    json += hex;
    json += "\"";
  }

  json += "],\"speed\":" + String(bgSpeed) + "}";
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
  AnimationMode newMode;

  if (name == "soccer") {
    newMode = SOCCER;
  }
  else if (name == "birthday") {
    newMode = BIRTHDAY;
  }
  else if (name == "goal") {
    newMode = GOAL;
  }
  else if (name == "image" && imageAvailable) {
    newMode = CUSTOM_IMAGE;
  }
  else if (name == "towers") {
    newMode = TOWERS;
  }
  else if (name == "pylon") {
    newMode = PYLON;
  }
  else if (name == "phases") {
    newMode = THREE_PHASE;
  }
  else if (name == "peru") {
    newMode = PERU_FLAG;
  }
  else {
    server.send(400, "text/plain", "Invalid animation");
    return;
  }

  stopGif();
  currentMode = newMode;

  ballY = 2.0;
  velocityY = 0.0;

  server.send(200, "application/json", "{\"success\":true}");
}

// BACKGROUND API  (style, c1, c2, c3 as RRGGBB hex, speed 1-10; all optional)
void handleBackground() {
  uint8_t newStyle = bgStyle;
  uint8_t newColors[3][3];
  memcpy(newColors, bgColors, sizeof(newColors));
  uint8_t newSpeed = bgSpeed;

  if (server.hasArg("style") &&
      !bgStyleFromName(server.arg("style"), newStyle)) {
    server.send(400, "text/plain", "Invalid background style");
    return;
  }

  const char* keys[3] = { "c1", "c2", "c3" };

  for (int i = 0; i < 3; i++) {
    if (server.hasArg(keys[i]) &&
        !parseHexColor(server.arg(keys[i]), newColors[i])) {
      server.send(400, "text/plain", "Invalid colour (use RRGGBB)");
      return;
    }
  }

  if (server.hasArg("speed")) {
    int v = server.arg("speed").toInt();
    if (v < 1 || v > 10) {
      server.send(400, "text/plain", "Speed must be 1-10");
      return;
    }
    newSpeed = (uint8_t)v;
  }

  bgStyle = newStyle;
  memcpy(bgColors, newColors, sizeof(bgColors));
  bgSpeed = newSpeed;

  if (displayReady) buildBgPalette();

  stopGif();
  currentMode = BACKGROUND;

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

  if (displayEnabled && currentMode == GIF_PLAYER) {
    gifBlitPending = true;   // redraw last frame immediately when switched back on
  }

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
    stopGif();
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

// ---------------- GIF API ----------------

// GET /api/gifs
void handleGifList() {
  if (!filesystemReady) {
    server.send(503, "application/json",
                "{\"success\":false,\"message\":\"Storage unavailable\"}");
    return;
  }

  String json = "{\"gifs\":[";
  bool first = true;

  File dir = LittleFS.open(GIF_DIR);

  if (dir && dir.isDirectory()) {
    File f = dir.openNextFile();

    while (f) {
      String n = f.name();
      int s = n.lastIndexOf('/');
      if (s >= 0) n = n.substring(s + 1);

      if (!f.isDirectory() && isValidGifName(n)) {
        if (!first) json += ",";
        first = false;
        json += "{\"name\":\"" + n + "\",\"size\":" + String((unsigned long)f.size()) + "}";
      }

      f.close();
      f = dir.openNextFile();
    }
    dir.close();
  }

  json += "],";
  json += "\"used\":" + String((unsigned long)LittleFS.usedBytes()) + ",";
  json += "\"total\":" + String((unsigned long)LittleFS.totalBytes()) + ",";
  json += "\"maxFiles\":" + String(MAX_GIF_FILES) + ",";
  json += "\"maxBytes\":" + String((unsigned long)MAX_GIF_BYTES) + ",";
  json += "\"active\":\"";
  json += (currentMode == GIF_PLAYER ? currentGifName : String(""));
  json += "\"}";

  server.send(200, "application/json", json);
}

// POST /api/gif/play?name=x.gif
void handleGifPlay() {
  if (!filesystemReady) {
    server.send(503, "text/plain", "Storage unavailable");
    return;
  }

  if (!server.hasArg("name")) {
    server.send(400, "text/plain", "Missing GIF name");
    return;
  }

  String name = server.arg("name");

  if (!isValidGifName(name) || !LittleFS.exists(gifPath(name))) {
    server.send(404, "text/plain", "GIF not found");
    return;
  }

  String previousName = currentGifName;
  currentGifName = name;

  if (!startGif()) {
    currentGifName = previousName;   // serviceGif() restarts the previous GIF if it was playing
    server.send(500, "text/plain", "Could not decode this GIF");
    return;
  }

  currentMode = GIF_PLAYER;
  server.send(200, "application/json", "{\"success\":true}");
}

// POST /api/gif/delete?name=x.gif
void handleGifDelete() {
  if (!filesystemReady) {
    server.send(503, "text/plain", "Storage unavailable");
    return;
  }

  if (!server.hasArg("name")) {
    server.send(400, "text/plain", "Missing GIF name");
    return;
  }

  String name = server.arg("name");

  if (!isValidGifName(name) || !LittleFS.exists(gifPath(name))) {
    server.send(404, "text/plain", "GIF not found");
    return;
  }

  if (currentGifName == name) {
    stopGif();
    if (currentMode == GIF_PLAYER) {
      currentMode = BIRTHDAY;
      ballY = 2.0;
      velocityY = 0.0;
    }
    currentGifName = "";
  }

  if (!LittleFS.remove(gifPath(name))) {
    server.send(500, "text/plain", "Could not delete GIF");
    return;
  }

  server.send(200, "application/json", "{\"success\":true}");
}

// POST /api/gif/clear  (delete every saved GIF)
void handleGifClear() {
  if (!filesystemReady) {
    server.send(503, "text/plain", "Storage unavailable");
    return;
  }

  stopGif();

  if (currentMode == GIF_PLAYER) {
    currentMode = BIRTHDAY;
    ballY = 2.0;
    velocityY = 0.0;
  }
  currentGifName = "";

  uint8_t removed = 0;

  // Remove one file per pass so the directory is never modified while iterating.
  for (int guard = 0; guard < 64; guard++) {
    String victim = "";

    File dir = LittleFS.open(GIF_DIR);

    if (!dir || !dir.isDirectory()) {
      if (dir) dir.close();
      break;
    }

    File f = dir.openNextFile();

    while (f) {
      String n = f.name();
      int s = n.lastIndexOf('/');
      if (s >= 0) n = n.substring(s + 1);

      bool isDir = f.isDirectory();
      f.close();

      if (!isDir && (isValidGifName(n) || n == "upload.tmp")) {
        victim = n;
        break;
      }

      f = dir.openNextFile();
    }

    dir.close();

    if (victim.length() == 0) break;
    if (!LittleFS.remove(gifPath(victim))) break;

    removed++;
  }

  server.send(200, "application/json",
              "{\"success\":true,\"removed\":" + String(removed) + "}");
}

void resetGifUpload() {
  if (gifUploadFile) gifUploadFile.close();
  gifUploadOk = false;
  gifUploadSize = 0;
  gifUploadName = "";
  gifUploadError = "No file received";
  gifUploadStatusCode = 400;
}

// POST /api/gif/upload  (response, sent after the whole upload finished)
void handleGifUpload() {
  if (!gifUploadOk) {
    if (filesystemReady) LittleFS.remove(GIF_TEMP_PATH);

    String json = "{\"success\":false,\"message\":\"" + gifUploadError + "\"}";
    server.send(gifUploadStatusCode, "application/json", json);
    Serial.println("GIF upload failed: " + gifUploadError);
    resetGifUpload();
    return;
  }

  String finalPath = gifPath(gifUploadName);
  String name = gifUploadName;

  if (LittleFS.exists(finalPath)) LittleFS.remove(finalPath);

  if (!LittleFS.rename(GIF_TEMP_PATH, finalPath)) {
    LittleFS.remove(GIF_TEMP_PATH);
    server.send(500, "application/json",
                "{\"success\":false,\"message\":\"Could not save GIF\"}");
    resetGifUpload();
    return;
  }

  // Validate by opening it; auto-play on success.
  String previousName = currentGifName;
  currentGifName = name;

  if (!startGif()) {
    LittleFS.remove(finalPath);
    currentGifName = previousName;
    server.send(400, "application/json",
                "{\"success\":false,\"message\":\"Not a valid or supported GIF\"}");
    Serial.println("GIF upload rejected: could not decode");
    resetGifUpload();
    return;
  }

  currentMode = GIF_PLAYER;

  server.send(200, "application/json",
              "{\"success\":true,\"name\":\"" + name + "\"}");

  Serial.println("GIF uploaded: " + name);
  resetGifUpload();
}

// POST /api/gif/upload  (data, called once per received chunk)
void handleGifUploadData() {
  HTTPUpload& upload = server.upload();

  if (upload.status == UPLOAD_FILE_START) {
    resetGifUpload();

    if (!filesystemReady) {
      gifUploadError = "Storage unavailable";
      gifUploadStatusCode = 503;
      return;
    }

    // Playback uses the same flash filesystem: close the file during upload.
    stopGif();

    gifUploadName = sanitizeGifName(upload.filename);

    if (!LittleFS.exists(GIF_DIR)) LittleFS.mkdir(GIF_DIR);

    if (!LittleFS.exists(gifPath(gifUploadName)) && countGifs() >= MAX_GIF_FILES) {
      gifUploadError = "GIF library is full (delete one first)";
      gifUploadStatusCode = 400;
      return;
    }

    size_t freeBytes = LittleFS.totalBytes() - LittleFS.usedBytes();

    if (freeBytes < 8192) {
      gifUploadError = "Not enough storage space";
      gifUploadStatusCode = 507;
      return;
    }

    if (server.hasArg("size")) {
      size_t declared = (size_t)server.arg("size").toInt();
      if (declared > MAX_GIF_BYTES) {
        gifUploadError = "GIF is too large";
        gifUploadStatusCode = 413;
        return;
      }
      if (declared + 4096 > freeBytes) {
        gifUploadError = "Not enough storage space";
        gifUploadStatusCode = 507;
        return;
      }
    }

    LittleFS.remove(GIF_TEMP_PATH);
    gifUploadFile = LittleFS.open(GIF_TEMP_PATH, "w");

    if (!gifUploadFile) {
      gifUploadError = "Could not create file";
      gifUploadStatusCode = 500;
      return;
    }

    gifUploadOk = true;
    Serial.println("GIF upload started: " + gifUploadName);
  }

  else if (upload.status == UPLOAD_FILE_WRITE) {
    if (!gifUploadOk) return;

    if (gifUploadSize + upload.currentSize > MAX_GIF_BYTES) {
      gifUploadOk = false;
      gifUploadError = "GIF is too large";
      gifUploadStatusCode = 413;
      gifUploadFile.close();
      return;
    }

    size_t written = gifUploadFile.write(upload.buf, upload.currentSize);

    if (written != upload.currentSize) {
      gifUploadOk = false;
      gifUploadError = "Storage full or write error";
      gifUploadStatusCode = 507;
      gifUploadFile.close();
      return;
    }

    gifUploadSize += written;
  }

  else if (upload.status == UPLOAD_FILE_END) {
    if (gifUploadFile) gifUploadFile.close();

    if (gifUploadOk && gifUploadSize < 32) {   // smaller than any GIF header + data
      gifUploadOk = false;
      gifUploadError = "File is empty or too small";
      gifUploadStatusCode = 400;
    }
  }

  else if (upload.status == UPLOAD_FILE_ABORTED) {
    gifUploadOk = false;
    gifUploadError = "Upload aborted";
    if (gifUploadFile) gifUploadFile.close();
    if (filesystemReady) LittleFS.remove(GIF_TEMP_PATH);
    Serial.println("GIF upload aborted!");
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
  server.on("/api/background", HTTP_POST, handleBackground);

  server.on("/api/image", HTTP_POST,
            handleImageUpload, handleImageUploadData);

  server.on("/api/gifs", HTTP_GET, handleGifList);
  server.on("/api/gif/play", HTTP_POST, handleGifPlay);
  server.on("/api/gif/delete", HTTP_POST, handleGifDelete);
  server.on("/api/gif/clear", HTTP_POST, handleGifClear);
  server.on("/api/gif/upload", HTTP_POST,
            handleGifUpload, handleGifUploadData);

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

  if (!LittleFS.exists(GIF_DIR)) {
    LittleFS.mkdir(GIF_DIR);
  }
  LittleFS.remove(GIF_TEMP_PATH);   // clean up any interrupted upload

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

  Serial.print("Storage used: ");
  Serial.print(LittleFS.usedBytes());
  Serial.print(" / ");
  Serial.println(LittleFS.totalBytes());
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

  config.double_buff = true;   // draw to a hidden buffer, swap whole frames (no flicker/tearing)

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

  initScenes();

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

  Serial.print("Free heap: ");
  Serial.println(ESP.getFreeHeap());
}

// MAIN LOOP
void loop() {
  if (serverReady) {
    server.handleClient();
  }

  unsigned long now = millis();

  if (currentMode == GIF_PLAYER) {
    serviceGif(now);
  }
  else if (now - previousFrame >= FRAME_INTERVAL) {
    previousFrame = now;
    updateDisplay();
  }
}
