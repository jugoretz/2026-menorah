/* Chanukah menorah -- original ESP32-WROOM-32, Arduino ESP32 Dev Module.
   Library: Adafruit NeoPixel. See ../Menorah_guide.md for wiring and tests.
   Physical indices run along the body chain. The GRBW base chain skips the shamash.
   No reed switch, dramatic events, Wi-Fi, or software power switch.
*/
#include <Arduino.h>
#include <Adafruit_NeoPixel.h>
#include <esp_arduino_version.h>
#include <esp_system.h>
#if !defined(CONFIG_IDF_TARGET_ESP32)
#error "Select ESP32 Dev Module for the original ESP32-WROOM-32."
#endif

// ---------- USER SETTINGS ----------
constexpr uint8_t CANDLE_COUNT = 9;       // Fixed: eight night candles plus center shamash
constexpr uint16_t BODY_PIXEL_COUNTS[CANDLE_COUNT] = {34,34,34,34,35,34,34,34,34};
constexpr uint16_t TOTAL_BODY_PIXELS = BODY_PIXEL_COUNTS[0] + BODY_PIXEL_COUNTS[1] +
  BODY_PIXEL_COUNTS[2] + BODY_PIXEL_COUNTS[3] + BODY_PIXEL_COUNTS[4] +
  BODY_PIXEL_COUNTS[5] + BODY_PIXEL_COUNTS[6] + BODY_PIXEL_COUNTS[7] + BODY_PIXEL_COUNTS[8];
uint16_t bodyPixelStarts[CANDLE_COUNT]; // cumulative offsets initialized in setup()
constexpr uint16_t BASE_PIXELS_PER_CANDLE = 2; // GRBW pixels per ordinary candle
constexpr uint16_t SHAMASH_BASE_PIXELS = 2;  // Replacement GRBW pixels on separate chain
constexpr uint8_t SHAMASH_INDEX = 4;      // Fixed center position, zero-based
constexpr bool NIGHT_FROM_HIGH_INDEX = true; // count night candles from high index, skipping shamash
constexpr uint8_t INITIAL_NIGHT = 8;     // 0..8; zero = shamash only
constexpr uint8_t INITIAL_MODE = 1;      // 1=uniform, 2=blue/white, 3=distinct colors
constexpr uint8_t BODY_BRIGHTNESS = 100;
constexpr uint8_t BASE_BRIGHTNESS = 100;
constexpr uint32_t BODY_INTERVAL_MS = 5UL * 60UL * 1000UL;
constexpr uint8_t BODY_DATA_PIN = 18;
constexpr uint8_t BASE_DATA_PIN = 19;
constexpr uint8_t SHAMASH_BASE_DATA_PIN = 17; // labeled on board as TX2 (GPIO17; original WROOM-32)
constexpr uint8_t NIGHT_CANDLE_COUNT = CANDLE_COUNT - 1;
constexpr uint8_t COLOR_BUTTON_PIN = 33; // normally-open button to GND
constexpr uint8_t NIGHT_BUTTON_PIN = 4;  // normally-open button to GND (GPIO4 is a boot strapping pin)
constexpr uint32_t BUTTON_DEBOUNCE_MS = 30;
constexpr uint32_t DOUBLE_CLICK_MS = 300; // single click fires after this window
// Physical candle index -> transistor's base resistor. Only installed candles attached.
constexpr uint8_t FILAMENT_PINS[9] = {25, 27, 14, 13, 26, 23, 22, 21, 32};
// GPIO33: single-click next arrangement, double-click next mode; GPIO4: next night.
constexpr uint32_t PWM_FREQUENCY = 5000;
constexpr uint8_t PWM_BITS = 8;
static_assert(CANDLE_COUNT == 9 && SHAMASH_INDEX == 4, "This version uses nine candles with a center shamash");
static_assert(SHAMASH_INDEX < CANDLE_COUNT, "Shamash must be an installed candle");
static_assert(INITIAL_NIGHT <= 8, "Night must be 0..8");
static_assert(INITIAL_MODE >= 1 && INITIAL_MODE <= 3, "Mode must be 1..3");
static_assert(BASE_PIXELS_PER_CANDLE > 0 && SHAMASH_BASE_PIXELS > 0, "Pixel counts must be positive");
static_assert(TOTAL_BODY_PIXELS == 307 &&
              uint32_t(BASE_PIXELS_PER_CANDLE)*CANDLE_COUNT <= 65535, "Too many pixels");
static_assert(BODY_INTERVAL_MS > 0, "Interval must be positive");

Adafruit_NeoPixel bodies(TOTAL_BODY_PIXELS, BODY_DATA_PIN, NEO_GRB + NEO_KHZ800);
Adafruit_NeoPixel bases(NIGHT_CANDLE_COUNT * BASE_PIXELS_PER_CANDLE, BASE_DATA_PIN, NEO_GRBW + NEO_KHZ800);
Adafruit_NeoPixel shamashBase(SHAMASH_BASE_PIXELS, SHAMASH_BASE_DATA_PIN, NEO_GRBW + NEO_KHZ800);
// Nine unique RGB triplets; mode 1 uses one throughout; mode 3 distributes all nine.
const uint8_t BODY_PALETTE[9][3] = {
  {255,0,0}, {255,80,0}, {0, 255, 110}, {80,255,0}, {255, 200, 0},
  {0,180,255}, {255, 0, 110}, {0,0,255}, {170, 55, 0}
};
// Warm palette tuned in the color lab for this installation. W stays ZERO.
const uint8_t AMBIENT_PALETTE[3][3] = {{255,90,0}, {255,115,0}, {255,135,0}};
// Mode 2: blue and white body-strip colors (independent of RGBW flame bases).
constexpr uint8_t BLUE_WHITE_BLUE[3] = {0, 0, 255};
constexpr uint8_t BLUE_WHITE_WHITE[3] = {255, 255, 255};
constexpr uint32_t AMBIENT_FADE_MS = 10000;
constexpr uint32_t AMBIENT_FRAME_MS = 20;
// Original lantern flicker: 12% dips, 10% flares, 78% ordinary targets;
// random intervals 70..220ms; 10ms smoothing steps with response 0.10.
struct FlameState {
  float brightness = 110;
  float target = 110;
  uint32_t lastUpdate = 0;
  uint32_t lastTarget = 0;
  uint32_t targetInterval = 70;
};
FlameState flames[CANDLE_COUNT];
bool active[CANDLE_COUNT] = {};
uint8_t night = INITIAL_NIGHT, mode = INITIAL_MODE, bodyPhase = 0, ambientPhase = 0;
uint32_t bodyStart = 0, ambientStart = 0, ambientFrame = 0;
bool bodyDirty = true, baseDirty = true, pwmOK = true;

void writeFilament(uint8_t i, uint8_t duty) {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcWrite(FILAMENT_PINS[i], duty); // 3.x addresses pins
#else
  ledcWrite(i, duty);              // 2.x addresses channels
#endif
}

void chooseTarget(uint8_t i, uint32_t now) {
  int event = random(100);
  flames[i].target = event < 12 ? random(35,70) :
                     event >= 90 ? random(175,201) : random(70,176);
  flames[i].lastTarget = now;
  flames[i].targetInterval = random(70,221);
}

void updateActive(uint32_t now) {
  for (uint8_t i=0; i<CANDLE_COUNT; ++i) {
    uint8_t rank = NIGHT_FROM_HIGH_INDEX ? CANDLE_COUNT-1-i : i;
    if (i != SHAMASH_INDEX) {
      if (NIGHT_FROM_HIGH_INDEX && SHAMASH_INDEX > i) --rank;
      if (!NIGHT_FROM_HIGH_INDEX && SHAMASH_INDEX < i) --rank;
    }
    bool on = i == SHAMASH_INDEX || rank < night;
    if (on && !active[i]) {
      flames[i].brightness = 110;
      flames[i].lastUpdate = now;
      chooseTarget(i, now);
    }
    active[i] = on;
    writeFilament(i, on ? uint8_t(flames[i].brightness) : 0);
  }
  bodyDirty = baseDirty = true;
}

void updateFlames(uint32_t now) {
  for (uint8_t i=0; i<CANDLE_COUNT; ++i) {
    if (!active[i] || now-flames[i].lastUpdate < 10) continue;
    flames[i].lastUpdate = now;
    if (now-flames[i].lastTarget >= flames[i].targetInterval) chooseTarget(i,now);
    flames[i].brightness += (flames[i].target-flames[i].brightness)*0.10f;
    writeFilament(i,uint8_t(flames[i].brightness));
  }
}

// Mode 1 has nine palette steps, mode 2 two arrangements, mode 3 nine rotations.
uint8_t phaseCount(uint8_t selectedMode) {
  return selectedMode == 2 ? 2 : 9;
}

void advanceBodySequence(uint32_t now) {
  ++bodyPhase;
  if (bodyPhase >= phaseCount(mode)) {
    bodyPhase = 0;
    mode = mode == 3 ? 1 : mode + 1;
  }
  bodyStart = now;
  bodyDirty = true;
}

void advanceBodyManually(uint32_t now) {
  // A single click advances inside the selected mode, wrapping within that mode.
  bodyPhase = (bodyPhase + 1) % phaseCount(mode);
  bodyStart = now;
  bodyDirty = true;
}

void switchBodyMode(uint32_t now) {
  mode = mode == 3 ? 1 : mode + 1;
  bodyPhase = 0;
  bodyStart = now;
  bodyDirty = true;
}

void updateBodies(uint32_t now) {
  uint32_t steps = (now - bodyStart) / BODY_INTERVAL_MS;
  if (steps) {
    // A complete automatic sequence is 9 + 2 + 9 = 20 steps.
    // Reduce large jumps, e.g. after a long pause, without looping thousands of times.
    const uint32_t remainder = (now - bodyStart) % BODY_INTERVAL_MS;
    steps %= 20;
    for (uint32_t step = 0; step < steps; ++step) advanceBodySequence(now);
    // Keep the timer aligned with the elapsed five-minute boundaries.
    bodyStart = now - remainder;
    bodyDirty = true;
  }
  if (!bodyDirty) return;
  bodies.clear();
  for (uint8_t i=0; i<CANDLE_COUNT; ++i) {
    if (!active[i]) continue;
    const uint8_t *c;
    if (mode == 1) {
      c = BODY_PALETTE[bodyPhase];
    } else if (mode == 2) {
      // Arrangement A: white shamash, all ordinary candles blue.
      // Arrangement B: physical index 0 blue, 1 white, 2 blue, etc.
      // The shamash remains white regardless of its index.
      bool white = (i == SHAMASH_INDEX) || (bodyPhase == 1 && (i % 2 == 1));
      c = white ? BLUE_WHITE_WHITE : BLUE_WHITE_BLUE;
    } else {
      // Mode 3: nine distinct colors; one click rotates them along the chain.
      c = BODY_PALETTE[(i + 9 - bodyPhase) % 9];
    }
    for (uint16_t p=0; p<BODY_PIXEL_COUNTS[i]; ++p)
      bodies.setPixelColor(bodyPixelStarts[i]+p,c[0],c[1],c[2]);
  }
  bodies.show();
  bodyDirty = false;
}

uint8_t lerp8(uint8_t a, uint8_t b, uint8_t amount) {
  return a + ((int16_t)(b-a)*amount)/255;
}

void updateBases(uint32_t now) {
  if (!baseDirty && now-ambientFrame < AMBIENT_FRAME_MS) return;
  ambientFrame = now;
  uint32_t steps = (now-ambientStart)/AMBIENT_FADE_MS;
  ambientStart += steps*AMBIENT_FADE_MS;
  ambientPhase = (ambientPhase+steps%3)%3;
  uint8_t next = (ambientPhase+1)%3;
  uint8_t amount = ((now-ambientStart)*255UL)/AMBIENT_FADE_MS;
  uint8_t r = lerp8(AMBIENT_PALETTE[ambientPhase][0],AMBIENT_PALETTE[next][0],amount);
  uint8_t g = lerp8(AMBIENT_PALETTE[ambientPhase][1],AMBIENT_PALETTE[next][1],amount);
  uint8_t b = lerp8(AMBIENT_PALETTE[ambientPhase][2],AMBIENT_PALETTE[next][2],amount);
  bases.clear();
  shamashBase.clear();
  for (uint8_t i=0; i<CANDLE_COUNT; ++i) {
    if (!active[i]) continue;
    if (i == SHAMASH_INDEX) {
      for (uint16_t p=0; p<SHAMASH_BASE_PIXELS; ++p)
        shamashBase.setPixelColor(p,r,g,b);
    } else {
      // Compact GRBW chain: physical index order with the shamash omitted.
     uint8_t baseIndex = i < SHAMASH_INDEX ? i : i - 1;
      for (uint16_t p=0; p<BASE_PIXELS_PER_CANDLE; ++p)
        bases.setPixelColor(uint16_t(baseIndex)*BASE_PIXELS_PER_CANDLE+p,bases.Color(r,g,b,0));
    }
  }
  if (NIGHT_CANDLE_COUNT) bases.show();
  shamashBase.show();
  baseDirty = false;
}

// Debounced GPIO33 color button. A single click changes arrangement only;
// a double click (two releases within 300ms) switches modes immediately.
// Delaying the single-click action prevents the first click of a double-click
// from changing the pattern before we switch modes.
void pollColorButton(uint32_t now) {
  static bool lastRaw = HIGH;
  static bool stable = HIGH;
  static uint32_t changedAt = 0;
  static bool pendingSingle = false;
  static uint32_t firstReleaseAt = 0;
  bool raw = digitalRead(COLOR_BUTTON_PIN);
  if (raw != lastRaw) {
    lastRaw = raw;
    changedAt = now;
  }
  if (raw != stable && now - changedAt >= BUTTON_DEBOUNCE_MS) {
    stable = raw;
    if (stable == HIGH) { // a fully debounced click ends on release
      if (pendingSingle && now - firstReleaseAt <= DOUBLE_CLICK_MS) {
        pendingSingle = false;
        switchBodyMode(now);
      } else {
        // If an earlier single has expired, it is processed below.
        if (pendingSingle) advanceBodyManually(now);
        pendingSingle = true;
        firstReleaseAt = now;
      }
    }
  }
  if (pendingSingle && now - firstReleaseAt > DOUBLE_CLICK_MS) {
    pendingSingle = false;
    advanceBodyManually(now);
  }
}

void advanceNight(uint32_t now) {
  night = (night + 1) % 9; // 8 -> 0 (shamash only) -> 1 ... -> 8
  updateActive(now);
}

void pollNightButton(uint32_t now) {
  static bool lastRaw = HIGH;
  static bool stable = HIGH;
  static uint32_t changedAt = 0;
  bool raw = digitalRead(NIGHT_BUTTON_PIN);
  if (raw != lastRaw) {
    lastRaw = raw;
    changedAt = now;
  }
  if (raw != stable && now - changedAt >= BUTTON_DEBOUNCE_MS) {
    stable = raw;
    if (stable == LOW) advanceNight(now);
  }
}

void printStatus() {
  Serial.printf("newnewNight %u, mode %u, installed %u, shamash %u; lit indices:",night,mode,CANDLE_COUNT,SHAMASH_INDEX);
  for (uint8_t i=0; i<CANDLE_COUNT; ++i) if (active[i]) Serial.printf(" %u",i);
  Serial.println();
}
void printHelp() {
  Serial.println("Commands (Enter / newline): m1, m2, m3, n0..n8, + (next night), c (next arrangement), s (status), ? (help).");
  Serial.println("Modes auto-cycle every 5 min (9/2/9 steps). GPIO33: single=next, double=mode; GPIO4: next night. Night 0=shamash only.");
}
void command(char *line, uint32_t now) {
  if (!strcmp(line,"m1") || !strcmp(line,"m2") || !strcmp(line,"m3")) {
    mode = line[1]-'0'; bodyPhase=0; bodyStart=now; bodyDirty=true;
  } else if (line[0]=='n' && line[1]>='0' && line[1]<='8' && line[2]=='\0') {
    night=line[1]-'0'; updateActive(now);
  } else if (!strcmp(line,"+")) {
    advanceNight(now);
  } else if (!strcmp(line,"c")) {
    advanceBodyManually(now);
  } else if (!strcmp(line,"?")) printHelp();
  else if (strcmp(line,"s")) { Serial.println("Unknown command. Type ? then Enter."); return; }
  printStatus();
}
void pollSerial(uint32_t now) {
  static char line[16];
  static uint8_t used=0;
  static bool overflow=false;
  // Bound work per loop so continuous input cannot starve the animations.
  for (uint8_t budget=0; budget<32 && Serial.available(); ++budget) {
    char ch=Serial.read();
    if (ch=='\r' || ch=='\n') {
      if (overflow) Serial.println("Command too long; discarded.");
      else if (used) { line[used]='\0'; command(line,now); }
      used=0; overflow=false;
    } else if (!overflow) {
      if (used<sizeof(line)-1) line[used++]=ch;
      else overflow=true;
    }
  }
}

void setup() {
  uint16_t offset = 0;
  for (uint8_t i=0; i<CANDLE_COUNT; ++i) {
    bodyPixelStarts[i] = offset;
    offset += BODY_PIXEL_COUNTS[i];
  }
  // Keep transistor drivers low before configuring PWM.
  for (uint8_t i=0; i<CANDLE_COUNT; ++i) {
    pinMode(FILAMENT_PINS[i],OUTPUT); digitalWrite(FILAMENT_PINS[i],LOW);
  }
  pinMode(COLOR_BUTTON_PIN, INPUT_PULLUP);
  pinMode(NIGHT_BUTTON_PIN, INPUT_PULLUP);
  Serial.begin(115200);
  Serial.println("NEW FILAMENT MAPPING VERSION");
  for (uint8_t i=0; i<CANDLE_COUNT; ++i) {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
    if (!ledcAttachChannel(FILAMENT_PINS[i],PWM_FREQUENCY,PWM_BITS,i)) pwmOK=false;
#else
    if (ledcSetup(i,PWM_FREQUENCY,PWM_BITS)==0) pwmOK=false;
    ledcAttachPin(FILAMENT_PINS[i],i);
#endif
    writeFilament(i,0);
  }
  bodies.begin();
  if (NIGHT_CANDLE_COUNT) bases.begin();
  shamashBase.begin();
  bodies.setBrightness(BODY_BRIGHTNESS); bases.setBrightness(BASE_BRIGHTNESS);
  shamashBase.setBrightness(BASE_BRIGHTNESS);
  bodies.clear(); bodies.show(); bases.clear();
  if (NIGHT_CANDLE_COUNT) bases.show();
  shamashBase.clear(); shamashBase.show();
  if (!pwmOK) { Serial.println("PWM setup failed; lighting stopped. Check board selection."); return; }
  randomSeed(esp_random());
  uint32_t now=millis();
  bodyStart=ambientStart=ambientFrame=now;
  updateActive(now); updateBodies(now); updateBases(now);
  printHelp(); printStatus();
}
void loop() {
  if (!pwmOK) return;
  uint32_t now=millis();
  pollSerial(now); pollColorButton(now); pollNightButton(now); updateFlames(now); updateBodies(now); updateBases(now);
}
