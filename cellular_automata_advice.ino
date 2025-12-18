#include <WiFi.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <TFT_eSPI.h>

// Replace with your network credentials
const char* ssid = "TP-Link_17FE";
const char* password = "17190015";

// --- TFT and Sprite Objects ---
TFT_eSPI tft = TFT_eSPI();
TFT_eSprite quoteSprite = TFT_eSprite(&tft); // Create a sprite object

// --- ZenQuotes API URL ---
const String apiURL = "https://zenquotes.io/api/random"; // Get a single random quote

// Include your custom font file here if needed (e.g., #include "HPSimplified20pt7b.h")
// Otherwise, built-in fonts are used.

//--------------    getting the life started and defining variables
// ----------------- Tuning -----------------
static int CELL_SIZE = 2;            // Pixels per cell (2..8). Larger = fewer cells = faster.
static bool WRAP_EDGES = true;       // Toroidal wrap; set false for hard edges
static uint16_t COLOR_BG = TFT_BLACK;
static uint16_t COLOR_ALIVE = TFT_GREEN;
static uint16_t COLOR_GRID = 0x0000; // dark gray grid (optional)
static bool SHOW_GRID = false;       // grid overlay (set true if you want cell boundaries)
static uint32_t TARGET_FPS = 24;     // target frames per second
static uint32_t SEED_PROB_PERMIL = 140; // initial alive probability in permil (0..1000)
static bool AUTO_RESEED_ON_STABLE = true;

// ----------------- Globals -----------------
int SCREEN_W = 0, SCREEN_H = 0;
int GRID_W   = 0, GRID_H   = 0;
size_t N_CELLS = 0;

// Two buffers for current and next generation
uint8_t* curr = nullptr; // 0 = dead, 1 = alive
uint8_t* nextBuf = nullptr;

// Generation counter & simple stability detection
uint32_t generation = 0;
uint32_t lastPopulation = 0;
uint32_t stableFrames = 0;

// Timing
uint32_t frameIntervalMs = 1000 / TARGET_FPS;
uint32_t lastFrameMs = 0;

// ----------------- Helpers -----------------
inline size_t idx(int x, int y) {
  return (size_t)y * GRID_W + (size_t)x;
}

void randomizeWorld(uint32_t permilAlive) {
  for (size_t i = 0; i < N_CELLS; ++i) {
    curr[i] = (random(1000) < (int)permilAlive) ? 1 : 0;
  }
  generation = 0;
  stableFrames = 0;
  lastPopulation = 0xFFFF; // force recompute
}

uint32_t populationCount(const uint8_t* buf) {
  uint32_t pop = 0;
  for (size_t i = 0; i < N_CELLS; ++i) pop += buf[i];
  return pop;
}

inline uint8_t getCell(const uint8_t* buf, int x, int y) {
  if (WRAP_EDGES) {
    if (x < 0) x = GRID_W - 1; else if (x >= GRID_W) x = 0;
    if (y < 0) y = GRID_H - 1; else if (y >= GRID_H) y = 0;
    return buf[idx(x, y)];
  } else {
    if (x < 0 || x >= GRID_W || y < 0 || y >= GRID_H) return 0;
    return buf[idx(x, y)];
  }
}

void stepLife() {
  // Conway's Game of Life rules:
  // - Any live cell with 2 or 3 live neighbours survives.
  // - Any dead cell with exactly 3 live neighbours becomes a live cell.
  // - All other live cells die in the next generation; all other dead cells stay dead.
  for (int y = 0; y < GRID_H; ++y) {
    for (int x = 0; x < GRID_W; ++x) {
      uint8_t n =
        getCell(curr, x-1, y-1) + getCell(curr, x, y-1) + getCell(curr, x+1, y-1) +
        getCell(curr, x-1, y)   /*center excluded*/       + getCell(curr, x+1, y) +
        getCell(curr, x-1, y+1) + getCell(curr, x, y+1) + getCell(curr, x+1, y+1);

      uint8_t c = curr[idx(x, y)];
      uint8_t v = 0;
      if (c) {
        v = (n == 2 || n == 3) ? 1 : 0;
      } else {
        v = (n == 3) ? 1 : 0;
      }
      nextBuf[idx(x, y)] = v;
    }
  }

  // Swap buffers
  uint8_t* tmp = curr;
  curr = nextBuf;
  nextBuf = tmp;
  generation++;

  // Stability detection
  uint32_t pop = populationCount(curr);
  if (pop == lastPopulation) {
    stableFrames++;
  } else {
    stableFrames = 0;
    lastPopulation = pop;
  }

  // Auto reseed if dead or stuck
  if (AUTO_RESEED_ON_STABLE) {
    if (pop == 0 || stableFrames > 300) { // ~10 seconds at 30 fps
      getAndDisplayQuote();
      
      readSpriteIntoCurr_readPixel();
      delay(20000); // wait so you can read it
    }
  }
}

void drawFrame() {
  quoteSprite.fillSprite(COLOR_BG);

  // Optional grid lines
  if (SHOW_GRID) {
    for (int x = 0; x <= GRID_W; ++x) {
      quoteSprite.drawFastVLine(x * CELL_SIZE, 0, SCREEN_H, COLOR_GRID);
    }
    for (int y = 0; y <= GRID_H; ++y) {
      quoteSprite.drawFastHLine(0, y * CELL_SIZE, SCREEN_W, COLOR_GRID);
    }
  }

  // Draw alive cells
  for (int y = 0; y < GRID_H; ++y) {
    int py = y * CELL_SIZE;
    for (int x = 0; x < GRID_W; ++x) {
      if (curr[idx(x, y)]) {
        int px = x * CELL_SIZE;
        quoteSprite.fillRect(px, py, CELL_SIZE, CELL_SIZE, COLOR_ALIVE);
      }
    }
  }


  quoteSprite.pushSprite(0, 0);
}
//


// reading initial screen into curr

// Simple read: sample center pixel via spr.readPixel(x, y).
// Works regardless of color depth, but slower due to function calls.
void readSpriteIntoCurr_readPixel() {
  if (!curr || CELL_SIZE <= 0 || GRID_W <= 0 || GRID_H <= 0) return;

  const uint16_t GREEN = 0x07E0;

  for (int gy = 0; gy < GRID_H; ++gy) {
    int pyc = gy * CELL_SIZE + (CELL_SIZE >> 1);
    if (pyc >= SCREEN_H) pyc = SCREEN_H - 1;

    for (int gx = 0; gx < GRID_W; ++gx) {
      int pxc = gx * CELL_SIZE + (CELL_SIZE >> 1);
      if (pxc >= SCREEN_W) pxc = SCREEN_W - 1;

      uint16_t c = quoteSprite.readPixel(pxc, pyc);
      curr[(size_t)gy * (size_t)GRID_W + (size_t)gx] = (c == GREEN) ? 1 : 0;
    }
  }
}


void connectToWiFi() {
  Serial.print("Connecting to WiFi...");
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nConnected to WiFi!");
}

void getAndDisplayQuote() {
  if (WiFi.status() == WL_CONNECTED) {
    HTTPClient http;
    http.begin(apiURL);

    int httpCode = http.GET();
    if (httpCode > 0) {
      String payload = http.getString();
      Serial.println(httpCode);
      Serial.println(payload);

      // Parse JSON response
      JsonDocument doc;
      // ZenQuotes API returns an array, so parse as an array
      DeserializationError error = deserializeJson(doc, payload);

      if (!error && doc.is<JsonArray>()) {
        JsonObject quoteObj = doc[0]; // Get the first element
        String quote = quoteObj["q"]; // Quote text
        String author = quoteObj["a"]; // Author name

        displayQuote(quote, author);
      } else {
        Serial.print(F("deserializeJson() failed: "));
        Serial.println(error.f_str());
        displayError("JSON Parse Failed");
      }
    } else {
      Serial.printf("Error on HTTP request: %s\n", http.errorToString(httpCode).c_str());
      displayError("HTTP Request Failed");
    }
    http.end(); // Free resources
  } else {
    displayError("WiFi Disconnected");
  }
}

void displayQuote(String quote, String author) {
  // Use sprite to prevent flickering
  quoteSprite.createSprite(tft.width(), tft.height()); // Create sprite matching screen size
  quoteSprite.fillSprite(TFT_BLACK); // Clear sprite background
  quoteSprite.setTextColor(TFT_GREEN);
  quoteSprite.setTextWrap(true); // Enable text wrapping

  // Set font and display quote (using built-in font 2, or your custom font)
  quoteSprite.setFreeFont(&FreeMonoBold9pt7b); // Example custom font. Use `tft.setTextFont(2);` for built-in.
  quoteSprite.setCursor(10, 30); // Set start position

  quoteSprite.println(quote);
  
  // Display author
  quoteSprite.setFreeFont(&FreeMono9pt7b); // Smaller font for the author
  // Position author at the bottom right
  int textWidth = quoteSprite.textWidth(author);
  quoteSprite.setCursor(tft.width() - textWidth - 30, tft.height() - 10);
  quoteSprite.println("- " + author);


  // Push the sprite to the TFT screen in one go
  quoteSprite.pushSprite(0, 0); 
  //quoteSprite.deleteSprite(); // Delete sprite to free memory
}

void displayError(String errorMessage) {
  tft.fillScreen(TFT_BLACK);
  tft.setTextColor(TFT_RED);
  tft.setCursor(10, 10);
  tft.println("Error: " + errorMessage);
}

// new game of life functions

void setup() {
  Serial.begin(115200);
  tft.init();
  tft.setRotation(3); // Adjust rotation as needed (0 to 3)

  // game of life stuff
  // Seed RNG
  
  tft.fillScreen(COLOR_BG);

  SCREEN_W = tft.width();
  SCREEN_H = tft.height();

  // Choose a reasonable cell size for performance based on resolution
  // (Optional heuristic: larger screens use larger cells)
  if (SCREEN_W * SCREEN_H > 300 * 200) {
    CELL_SIZE = 3; // if big screen, increase cell size
  }

  GRID_W = SCREEN_W / CELL_SIZE;
  GRID_H = SCREEN_H / CELL_SIZE;
  N_CELLS = (size_t)GRID_W * (size_t)GRID_H;

  // Create sprite with 16-bit color (RGB565). If tight on RAM, use 8-bit.
  quoteSprite.setColorDepth(16);
  if (quoteSprite.createSprite(SCREEN_W, SCREEN_H) == nullptr) {
    // Fallback: 8-bit color depth to save RAM
    quoteSprite.setColorDepth(8);
    if (quoteSprite.createSprite(SCREEN_W, SCREEN_H) == nullptr) {
      // Final fallback: increase cell size and try again
      CELL_SIZE = max(4, CELL_SIZE);
      GRID_W = SCREEN_W / CELL_SIZE;
      GRID_H = SCREEN_H / CELL_SIZE;
      N_CELLS = (size_t)GRID_W * (size_t)GRID_H;
      if (quoteSprite.createSprite(SCREEN_W, SCREEN_H) == nullptr) {
        // If still failing, freeze with message
        tft.setTextColor(TFT_RED, COLOR_BG);
        tft.drawCentreString("Sprite alloc failed.\nReduce resolution or enable PSRAM.", SCREEN_W/2, SCREEN_H/2 - 10, 2);
        while (true) delay(1000);
      }
    }
  }

  // Allocate buffers
  curr    = (uint8_t*)malloc(N_CELLS);
  nextBuf = (uint8_t*)malloc(N_CELLS);
  if (!curr || !nextBuf) {
    tft.setTextColor(TFT_RED, COLOR_BG);
    tft.drawCentreString("Grid alloc failed.\nEnable PSRAM or increase CELL_SIZE.", SCREEN_W/2, SCREEN_H/2 - 10, 2);
    while (true) delay(1000);
  }



  connectToWiFi();
  getAndDisplayQuote();
  
  readSpriteIntoCurr_readPixel();
  delay(20000); // wait so that you can read it
}

void loop() {
  uint32_t now = millis();
  if (now - lastFrameMs >= frameIntervalMs) {
    lastFrameMs = now;
    stepLife();
    drawFrame();
  }
  // Add a delay or a mechanism to fetch a new quote periodically (e.g., every minute) 
  
}
