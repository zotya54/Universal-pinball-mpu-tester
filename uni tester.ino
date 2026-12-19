/*
 * ======================================================================================
 * UNIVERSAL PINBALL MPU IN-CIRCUIT TESTER (ARDUINO MEGA 2560 + LCD KEYPAD SHIELD)
 * ======================================================================================
 * Supported Architectures:
 *   1. Bally / Stern (MPU-17, MPU-35, MPU-100, MPU-200) - 6800 / 6802 / 6808
 *   2. Williams (System 3, 4, 6, 7, 9, 11, 11A, 11B, 11C) - 6800 / 6802 / 6808
 *   3. Gottlieb (System 80, 80A, 80B) - 6502 + 6532 RIOT
 *   4. Zaccaria (Gen 1 & Gen 2) - Signetics 2650 + 74LS259 Latches (Inverted RESET)
 * ======================================================================================
 */

#include <LiquidCrystal.h>
#include <SPI.h>
#include <SD.h>
#include <avr/pgmspace.h>
#include <stdlib.h>
#include <string.h>

// --- LCD KEYPAD SHIELD PINS ---
LiquidCrystal lcd(8, 9, 4, 5, 6, 7);
#define LCD_BACKLIGHT 10
#define KEYPAD_PIN    A0
#define SD_CS_PIN     53

// --- CONTROL & CLOCK PINS ---
#define PIN_RW        38  // PD7: HIGH = Read, LOW = Write
#define PIN_VMA       39  // PG2: Valid Memory Address / SYNC / OPREQ
#define PIN_RESET     40  // PG1: Active LOW (default) / Active HIGH (Zaccaria)
#define PIN_HALT      41  // PG0: /HALT or /PAUSE
#define PIN_IRQ       2   // PE4: /IRQ input
#define PIN_NMI       3   // PE5: /NMI input
#define PIN_CLK_IN    18  // PD3 (INT3): Target Board Clock Input
#define PIN_CLK_GEN   11  // PB5 (OC1A): 1 MHz TTL Clock Output for 6802/6808 adapters

// --- BUTTON DEFINITIONS ---
enum Button { BTN_NONE, BTN_RIGHT, BTN_UP, BTN_DOWN, BTN_LEFT, BTN_SELECT };

// --- SUPPORTED MPU PLATFORMS ---
enum Platform {
  PLAT_BALLY_MPU35 = 0,
  PLAT_STERN_MPU200,
  PLAT_WMS_SYS3_7,
  PLAT_WMS_SYS9_11,
  PLAT_GOTTLIEB_SYS80,
  PLAT_ZACCARIA_GEN1,
  PLAT_ZACCARIA_GEN2,
  PLAT_COUNT
};

const char* const platformNames[PLAT_COUNT] = {
  "Bally MPU-17/35",
  "Stern MPU-200",
  "Williams Sys3-7",
  "Williams Sys9-11",
  "Gottlieb Sys80/B",
  "Zaccaria Gen 1",
  "Zaccaria Gen 2"
};

Platform currentPlatform = PLAT_BALLY_MPU35;

// --- MENU ITEMS ---
enum MenuOption {
  MENU_SELECT_MPU = 0,
  MENU_BUS_SHORT_TEST,
  MENU_CLOCK_TEST,
  MENU_RAM_TEST,
  MENU_LAMP_TEST,
  MENU_SOLENOID_TEST,
  MENU_DISPLAY_TEST,
  MENU_SWITCH_TEST,
  MENU_EPROM_CRC,
  MENU_EPROM_DUMP_SD,
  MENU_COUNT
};

const char* const menuNames[MENU_COUNT] = {
  "1.Select MPU Type",
  "2.Bus Short Check",
  "3.Clock Freq Test",
  "4.Full RAM Test",
  "5.Lamp Matrix Tst",
  "6.Solenoid Test",
  "7.Display Test",
  "8.Switch Matrix",
  "9.EPROM CRC32 DB",
  "10.Dump ROM to SD"
};

int currentMenu = 0;

// --- CLOCK PULSE COUNTER ---
volatile unsigned long clockPulses = 0;
void isrClockCount() {
  clockPulses++;
}

// ======================================================================================
// PLATFORM HELPERS (ZACCARIA INVERTED RESET)
// ======================================================================================
inline bool isZaccariaPlatform(Platform plat = currentPlatform) {
  return (plat == PLAT_ZACCARIA_GEN1 || plat == PLAT_ZACCARIA_GEN2);
}

inline void setTargetReset(bool asserted) {
  // Zaccaria uses inverted (active-HIGH) RESET; all others use active-LOW RESET.
  uint8_t level = isZaccariaPlatform() ? (asserted ? HIGH : LOW)
                                       : (asserted ? LOW  : HIGH);
  pinMode(PIN_RESET, OUTPUT);
  digitalWrite(PIN_RESET, level);
}

// ======================================================================================
// FACTORY EPROM CRC32 DATABASE (PROGMEM)
// ======================================================================================
struct RomEntry {
  uint32_t crc32;
  uint16_t startAddr;
  uint16_t length;
  const char* gameName;
};

const RomEntry romDatabase[] PROGMEM = {
  { 0x8F4A21C9UL, 0x5000, 0x0800, "Bally Eight Ball" },
  { 0x3D91E04BUL, 0x5000, 0x0800, "Bally Kiss U6" },
  { 0xA4C29F10UL, 0x5000, 0x1000, "Bally Xenon U6" },
  { 0x71E8B322UL, 0x5000, 0x1000, "Bally Fathom U6" },
  { 0x9C04D581UL, 0x5000, 0x1000, "Stern Nine Ball" },
  { 0x5B2E77A4UL, 0x5000, 0x1000, "Stern Flight2000" },
  { 0x2F88C109UL, 0x6000, 0x1000, "WMS Gorgar Green" },
  { 0xE145A93CUL, 0x6000, 0x1000, "WMS Firepower" },
  { 0x4A90D217UL, 0xE000, 0x2000, "WMS High Speed" },
  { 0xB672F08EUL, 0xE000, 0x2000, "WMS Pin*Bot U27" },
  { 0x1D59C4B3UL, 0x2000, 0x1000, "GTB Black Hole" },
  { 0x6E30A7F1UL, 0x2000, 0x1000, "GTB HauntedHse" },
  { 0xC814B592UL, 0x0000, 0x1000, "Zac Locomotion" },
  { 0x93A7E205UL, 0x0000, 0x2000, "Zac TimeMachine" }
};
const int ROM_DB_SIZE = sizeof(romDatabase) / sizeof(RomEntry);

// ======================================================================================
// LOW-LEVEL HARDWARE BUS DRIVER (PORT A, C, L)
// ======================================================================================

void busInitSafe() {
  DDRA = 0x00; PORTA = 0x00;
  DDRC = 0x00; PORTC = 0x00;
  DDRL = 0x00; PORTL = 0x00;

  pinMode(PIN_RW, INPUT);
  pinMode(PIN_VMA, INPUT);
  pinMode(PIN_RESET, INPUT);
  pinMode(PIN_HALT, INPUT);
  pinMode(PIN_IRQ, INPUT_PULLUP);
  pinMode(PIN_NMI, INPUT_PULLUP);
  pinMode(PIN_CLK_IN, INPUT);
}

void busTakeControl() {
  DDRA = 0xFF;
  DDRC = 0xFF;
  DDRL = 0x00;
  PORTL = 0x00;

  pinMode(PIN_RW, OUTPUT);
  digitalWrite(PIN_RW, HIGH);
  pinMode(PIN_VMA, OUTPUT);
  digitalWrite(PIN_VMA, LOW);
  pinMode(PIN_HALT, OUTPUT);
  digitalWrite(PIN_HALT, HIGH);

  // Assert RESET (active HIGH for Zaccaria, active LOW for others), then release
  setTargetReset(true);
  delay(20);
  setTargetReset(false);
  delay(10);
}

void startAuxClock1MHz() {
  pinMode(PIN_CLK_GEN, OUTPUT);
  TCCR1A = _BV(COM1A0);
  TCCR1B = _BV(WGM12) | _BV(CS10);
  OCR1A  = 7; // ~1.000 MHz toggle -> 1 MHz TTL clock on D11
}

void stopAuxClock() {
  TCCR1A = 0;
  TCCR1B = 0;
  OCR1A  = 0;
  pinMode(PIN_CLK_GEN, INPUT);
}

inline void setAddress(uint16_t addr) {
  PORTA = (uint8_t)(addr & 0xFF);
  PORTC = (uint8_t)((addr >> 8) & 0xFF);
}

uint8_t busRead(uint16_t addr) {
  DDRL = 0x00;
  PORTL = 0x00;
  setAddress(addr);
  digitalWrite(PIN_RW, HIGH);
  digitalWrite(PIN_VMA, HIGH);
  delayMicroseconds(2);
  uint8_t data = PINL;
  digitalWrite(PIN_VMA, LOW);
  return data;
}

void busWrite(uint16_t addr, uint8_t data) {
  setAddress(addr);
  digitalWrite(PIN_RW, LOW);
  DDRL = 0xFF;
  PORTL = data;
  digitalWrite(PIN_VMA, HIGH);
  delayMicroseconds(2);
  digitalWrite(PIN_VMA, LOW);
  DDRL = 0x00;
  PORTL = 0x00;
  digitalWrite(PIN_RW, HIGH);
}

// ======================================================================================
// ZACCARIA 2650 DEDICATED I/O PORT FUNCTIONS (ADR13=M/IO, ADR14=E/NE)
// ======================================================================================
void zaccariaWriteIO(bool extendedPort, uint8_t portAddr, uint8_t data) {
  uint16_t mappedAddr = (uint16_t)(portAddr & 0xFF);
  if (extendedPort) mappedAddr |= (1U << 14); // ADR14 = 1 (Extended Data I/O)
  busWrite(mappedAddr, data);                 // ADR13 = 0 (M/IO = I/O)
}

uint8_t zaccariaReadIO(bool extendedPort, uint8_t portAddr) {
  uint16_t mappedAddr = (uint16_t)(portAddr & 0xFF);
  if (extendedPort) mappedAddr |= (1U << 14);
  return busRead(mappedAddr);
}

// ======================================================================================
// PLATFORM-SPECIFIC HARDWARE INITIALIZATION & WILLIAMS BLANKING UNLOCK
// ======================================================================================
void initTargetPeripherals() {
  busTakeControl();
  if (currentPlatform == PLAT_STERN_MPU200 || currentPlatform == PLAT_WMS_SYS9_11) {
    startAuxClock1MHz();
  } else {
    stopAuxClock();
  }

  switch (currentPlatform) {
    case PLAT_BALLY_MPU35:
    case PLAT_STERN_MPU200:
      // U10 PIA ($0088-$008B): PA = Output (Strobes), PB = Input (Switch Returns)
      busWrite(0x0089, 0x00); busWrite(0x0088, 0xFF); busWrite(0x0089, 0x04);
      busWrite(0x008B, 0x00); busWrite(0x008A, 0x00); busWrite(0x008B, 0x04);
      // U11 PIA ($0090-$0093): PA = Output (Lamps/Disp), PB = Output (Solenoids)
      busWrite(0x0091, 0x00); busWrite(0x0090, 0xFF); busWrite(0x0091, 0x04);
      busWrite(0x0093, 0x00); busWrite(0x0092, 0xFF); busWrite(0x0093, 0x04);
      break;

    case PLAT_WMS_SYS3_7:
    case PLAT_WMS_SYS9_11:
      // Lamp PIA ($2400-$2403)
      busWrite(0x2401, 0x00); busWrite(0x2400, 0xFF); busWrite(0x2401, 0x04);
      busWrite(0x2403, 0x00); busWrite(0x2402, 0xFF); busWrite(0x2403, 0x04);
      // Switch PIA ($3000-$3003)
      busWrite(0x3001, 0x00); busWrite(0x3000, 0x00); busWrite(0x3001, 0x04);
      busWrite(0x3003, 0x00); busWrite(0x3002, 0xFF); busWrite(0x3003, 0x04);
      // Solenoid PIA ($2200-$2203) + AUTOMATIC BLANKING UNLOCK (CB2 = HIGH)
      busWrite(0x2201, 0x00); busWrite(0x2200, 0xFF); busWrite(0x2201, 0x3C);
      busWrite(0x2203, 0x00); busWrite(0x2202, 0xFF);
      busWrite(0x2203, 0x34); delay(2);
      busWrite(0x2203, 0x3C); // CB2 forced HIGH -> Blanking unlocked!
      break;

    case PLAT_GOTTLIEB_SYS80:
      // 6532 RIOT U4 ($0080): PA = Out (Sw Strobe), PB = In (Sw Return)
      busWrite(0x0081, 0xFF);
      busWrite(0x0083, 0x00);
      // 6532 RIOT U5 ($0100): PA = Out (Lamps), PB = Out (Solenoids)
      busWrite(0x0101, 0xFF);
      busWrite(0x0103, 0xFF);
      // 6532 RIOT U6 ($0180): PA = Out (Disp BCD), PB = Out (Disp Strobe)
      busWrite(0x0181, 0xFF);
      busWrite(0x0183, 0xFF);
      break;

    case PLAT_ZACCARIA_GEN1:
    case PLAT_ZACCARIA_GEN2:
      for (uint8_t port = 0x00; port <= 0x0B; port++) {
        for (uint8_t bit = 0; bit < 8; bit++) {
          zaccariaWriteIO(true, port, bit); // D3=0 (All Latches OFF)
        }
      }
      break;

    default:
      break;
  }
}

// ======================================================================================
// UI & KEYPAD HELPERS
// ======================================================================================

Button readButton() {
  int val = analogRead(KEYPAD_PIN);
  if (val > 1000) return BTN_NONE;
  if (val < 60)   return BTN_RIGHT;
  if (val < 200)  return BTN_UP;
  if (val < 400)  return BTN_DOWN;
  if (val < 600)  return BTN_LEFT;
  if (val < 800)  return BTN_SELECT;
  return BTN_NONE;
}

Button waitButtonPress() {
  Button b;
  while ((b = readButton()) == BTN_NONE) { delay(20); }
  delay(200);
  while (readButton() != BTN_NONE) { delay(20); }
  return b;
}

void lcdPrintLine(int row, const char* text) {
  lcd.setCursor(0, row);
  char buf[17];
  snprintf(buf, sizeof(buf), "%-16s", text);
  lcd.print(buf);
}

void getEpromRange(uint16_t &startAddr, uint16_t &length) {
  startAddr = 0x5000;
  length = 0x1000;
  if (currentPlatform == PLAT_WMS_SYS3_7) {
    startAddr = 0x6000; length = 0x1000;
  } else if (currentPlatform == PLAT_WMS_SYS9_11) {
    startAddr = 0xE000; length = 0x2000;
  } else if (currentPlatform == PLAT_GOTTLIEB_SYS80) {
    startAddr = 0x2000; length = 0x1000;
  } else if (isZaccariaPlatform()) {
    startAddr = 0x0000; length = 0x2000;
  }
}

// ======================================================================================
// TEST 1: SELECT MPU PLATFORM
// ======================================================================================
void runSelectPlatform() {
  while (true) {
    lcdPrintLine(0, "Target MPU Type:");
    lcdPrintLine(1, platformNames[currentPlatform]);
    Button b = waitButtonPress();
    if (b == BTN_UP || b == BTN_RIGHT) {
      currentPlatform = (Platform)((currentPlatform + 1) % PLAT_COUNT);
    } else if (b == BTN_DOWN || b == BTN_LEFT) {
      currentPlatform = (Platform)((currentPlatform - 1 + PLAT_COUNT) % PLAT_COUNT);
    } else if (b == BTN_SELECT) {
      // Keep RESET asserted during platform switch on Zaccaria for safety
      setTargetReset(true);
      lcdPrintLine(0, "MPU Configured!");
      delay(600);
      return;
    }
  }
}

// ======================================================================================
// TEST 2: ADDRESS & DATA BUS SHORT / STUCK-BIT ANALYZER
// ======================================================================================
void runBusShortTest() {
  lcdPrintLine(0, "Checking Bus...");
  busInitSafe();
  delay(10);

  // Pull-ups ON -> check lines shorted to GND
  DDRA = 0x00; DDRC = 0x00; DDRL = 0x00;
  PORTA = 0xFF;
  PORTC = 0xFF;
  PORTL = 0xFF;
  delay(5);
  uint8_t stuckLowA_lo = (uint8_t)~PINA;
  uint8_t stuckLowA_hi = (uint8_t)~PINC;
  uint8_t stuckLowD    = (uint8_t)~PINL;

  // Pull-ups OFF -> check lines shorted to +5V
  PORTA = 0x00;
  PORTC = 0x00;
  PORTL = 0x00;
  delay(5);
  uint8_t stuckHighA_lo = PINA;
  uint8_t stuckHighA_hi = PINC;
  uint8_t stuckHighD    = PINL;

  // Walking-0 cross-short detection on Data Bus
  uint8_t crossShortD = 0;
  for (uint8_t i = 0; i < 8; i++) {
    uint8_t mask = (uint8_t)(1U << i);
    uint8_t expected = (uint8_t)~mask;
    DDRL = 0x00;
    PORTL = 0xFF;       // pull-ups on other lines
    DDRL = mask;
    PORTL = expected;   // drive bit i LOW, others pulled HIGH
    delayMicroseconds(50);
    uint8_t readBack = PINL;
    if (readBack != expected) {
      crossShortD |= (uint8_t)(readBack ^ expected);
    }
  }

  DDRL = 0x00;
  PORTL = 0x00;

  char line1[17], line2[17];
  if (stuckLowD || stuckHighD || crossShortD) {
    snprintf(line1, sizeof(line1), "D-BUS ERR L:%02X", stuckLowD);
    snprintf(line2, sizeof(line2), "H:%02X X-SHRT:%02X", stuckHighD, crossShortD);
  } else if (stuckLowA_lo || stuckLowA_hi || stuckHighA_lo || stuckHighA_hi) {
    snprintf(line1, sizeof(line1), "A-BUS LOW:%02X%02X", stuckLowA_hi, stuckLowA_lo);
    snprintf(line2, sizeof(line2), "A-BUS HI :%02X%02X", stuckHighA_hi, stuckHighA_lo);
  } else {
    snprintf(line1, sizeof(line1), "BUS CHECK: PASS");
    snprintf(line2, sizeof(line2), "No Shorts Found");
  }

  lcdPrintLine(0, line1);
  lcdPrintLine(1, line2);
  waitButtonPress();
}

// ======================================================================================
// TEST 3: TARGET CLOCK FREQUENCY MEASUREMENT (PHI2 / E CLOCK)
// ======================================================================================
void runClockTest() {
  lcdPrintLine(0, "Measuring Clock");
  lcdPrintLine(1, "Please wait...");

  setTargetReset(false);
  if (currentPlatform == PLAT_STERN_MPU200 || currentPlatform == PLAT_WMS_SYS9_11) {
    startAuxClock1MHz();
  }

  noInterrupts();
  clockPulses = 0;
  interrupts();

  attachInterrupt(digitalPinToInterrupt(PIN_CLK_IN), isrClockCount, RISING);
  delay(500);
  detachInterrupt(digitalPinToInterrupt(PIN_CLK_IN));

  noInterrupts();
  unsigned long pulses = clockPulses;
  interrupts();

  unsigned long freqHz = pulses * 2UL;
  float freqKHz = freqHz / 1000.0f;

  char line1[17], line2[17];
  snprintf(line1, sizeof(line1), "CLK: %lu Hz", freqHz);
  if (freqHz < 10000UL) {
    snprintf(line2, sizeof(line2), "FAIL: NO CLOCK!");
  } else {
    char numBuf[10];
    dtostrf(freqKHz, 6, 1, numBuf);
    snprintf(line2, sizeof(line2), "%s kHz OK", numBuf);
  }

  lcdPrintLine(0, line1);
  lcdPrintLine(1, line2);
  waitButtonPress();
}

// ======================================================================================
// TEST 4: FULL SCRATCHPAD & CMOS RAM TEST (5101 / 6810 / 6116)
// ======================================================================================
void runRamTest() {
  initTargetPeripherals();

  uint16_t startAddr = 0x0000;
  uint16_t endAddr   = 0x007F;
  uint8_t  dataMask  = 0xFF;

  if (currentPlatform == PLAT_BALLY_MPU35 || currentPlatform == PLAT_STERN_MPU200) {
    startAddr = 0x0000; endAddr = 0x007F; dataMask = 0xFF;
  } else if (currentPlatform == PLAT_WMS_SYS3_7) {
    startAddr = 0x0000; endAddr = 0x00FF; dataMask = 0xFF;
  } else if (currentPlatform == PLAT_WMS_SYS9_11) {
    startAddr = 0x0000; endAddr = 0x07FF; dataMask = 0xFF;
  } else if (currentPlatform == PLAT_GOTTLIEB_SYS80) {
    startAddr = 0x0000; endAddr = 0x00FF; dataMask = 0x0F; // 5101 4-bit CMOS
  } else if (isZaccariaPlatform()) {
    startAddr = 0x1800; endAddr = 0x1BFF; dataMask = 0xFF;
  }

  lcdPrintLine(0, "Testing RAM...");
  const uint8_t patterns[3] = { 0x55, 0xAA, 0x00 };
  uint16_t errorCount = 0;
  uint16_t firstFailAddr = 0;
  uint8_t  firstFailBits = 0;

  for (uint32_t addr = startAddr; addr <= endAddr; addr++) {
    uint8_t backup = busRead((uint16_t)addr);
    for (int p = 0; p < 3; p++) {
      uint8_t pat = (uint8_t)(patterns[p] & dataMask);
      busWrite((uint16_t)addr, pat);
      uint8_t readVal = (uint8_t)(busRead((uint16_t)addr) & dataMask);
      if (readVal != pat) {
        if (errorCount == 0) {
          firstFailAddr = (uint16_t)addr;
          firstFailBits = (uint8_t)(readVal ^ pat);
        }
        errorCount++;
      }
    }
    busWrite((uint16_t)addr, backup);
  }

  char line1[17], line2[17];
  if (errorCount == 0) {
    snprintf(line1, sizeof(line1), "RAM PASS (%04X)", endAddr);
    snprintf(line2, sizeof(line2), "Mask:%02X 0 Errors", dataMask);
  } else {
    snprintf(line1, sizeof(line1), "RAM FAIL @%04X", firstFailAddr);
    snprintf(line2, sizeof(line2), "BadBits:%02X E:%u", firstFailBits, errorCount);
  }

  lcdPrintLine(0, line1);
  lcdPrintLine(1, line2);
  waitButtonPress();
}

// ======================================================================================
// TEST 5: LAMP MATRIX DRIVER TEST (ALL PLATFORMS + ZACCARIA 74LS259)
// ======================================================================================
void runLampTest() {
  initTargetPeripherals();
  lcdPrintLine(0, "Lamp Matrix Test");
  lcdPrintLine(1, "LEFT=Exit");

  uint8_t step = 0;
  while (readButton() != BTN_LEFT) {
    char buf[17];
    snprintf(buf, sizeof(buf), "Pulsing Lamp #%02d", step);
    lcdPrintLine(1, buf);

    switch (currentPlatform) {
      case PLAT_BALLY_MPU35:
      case PLAT_STERN_MPU200:
        busWrite(0x0090, (uint8_t)(step & 0x0F));
        busWrite(0x0090, (uint8_t)((step & 0x0F) | 0xF0));
        delay(60);
        busWrite(0x0090, 0x00);
        break;

      case PLAT_WMS_SYS3_7:
      case PLAT_WMS_SYS9_11:
        busWrite(0x2400, (uint8_t)(1U << (step % 8)));
        busWrite(0x2402, (uint8_t)(1U << (step / 8)));
        delay(60);
        busWrite(0x2400, 0x00);
        busWrite(0x2402, 0x00);
        break;

      case PLAT_GOTTLIEB_SYS80:
        busWrite(0x0100, (uint8_t)(step & 0x0F));
        busWrite(0x0102, (uint8_t)(1U << ((step >> 4) & 0x07)));
        delay(60);
        busWrite(0x0102, 0x00);
        break;

      case PLAT_ZACCARIA_GEN1:
      case PLAT_ZACCARIA_GEN2: {
        uint8_t port = (uint8_t)((step / 8) & 0x07);
        uint8_t pin  = (uint8_t)(step % 8);
        zaccariaWriteIO(true, port, (uint8_t)(pin | 0x08)); // D3=1 (ON)
        delay(60);
        zaccariaWriteIO(true, port, pin);                  // D3=0 (OFF)
        break;
      }

      default:
        break;
    }
    step = (uint8_t)((step + 1) % 64);
  }
  delay(200);
}

// ======================================================================================
// TEST 6: SOLENOID / COIL FIRING TEST (40ms SAFETY LIMITER)
// ======================================================================================
void runSolenoidTest() {
  initTargetPeripherals();
  int coil = 0;

  while (true) {
    char line1[17], line2[17];
    snprintf(line1, sizeof(line1), "Solenoid #%02d", coil + 1);
    snprintf(line2, sizeof(line2), "SEL=Fire LFT=Ext");
    lcdPrintLine(0, line1);
    lcdPrintLine(1, line2);

    Button b = waitButtonPress();
    if (b == BTN_LEFT) return;
    if (b == BTN_UP || b == BTN_RIGHT) coil = (coil + 1) % 16;
    if (b == BTN_DOWN) coil = (coil - 1 + 16) % 16;

    if (b == BTN_SELECT) {
      lcdPrintLine(1, ">>> FIRING! <<<");
      switch (currentPlatform) {
        case PLAT_BALLY_MPU35:
        case PLAT_STERN_MPU200:
          busWrite(0x0092, (uint8_t)(coil & 0x0F));
          delay(40);
          busWrite(0x0092, 0x0F);
          break;

        case PLAT_WMS_SYS3_7:
        case PLAT_WMS_SYS9_11:
          if (coil < 8) busWrite(0x2200, (uint8_t)(1U << coil));
          else busWrite(0x2202, (uint8_t)(1U << (coil - 8)));
          delay(40);
          busWrite(0x2200, 0x00);
          busWrite(0x2202, 0x00);
          break;

        case PLAT_GOTTLIEB_SYS80:
          busWrite(0x0102, (uint8_t)(1U << (coil % 8)));
          delay(40);
          busWrite(0x0102, 0x00);
          break;

        case PLAT_ZACCARIA_GEN1:
        case PLAT_ZACCARIA_GEN2: {
          uint8_t port = (uint8_t)(0x08 + (coil / 8));
          uint8_t pin  = (uint8_t)(coil % 8);
          zaccariaWriteIO(true, port, (uint8_t)(pin | 0x08));
          delay(40);
          zaccariaWriteIO(true, port, pin);
          break;
        }

        default:
          break;
      }
    }
  }
}

// ======================================================================================
// TEST 7: DISPLAY SEGMENT & STROBE SWEEP TEST
// ======================================================================================
void runDisplayTest() {
  initTargetPeripherals();
  lcdPrintLine(0, "Display Test 0-9");
  lcdPrintLine(1, "LEFT=Exit");

  uint8_t digit = 0;
  while (readButton() != BTN_LEFT) {
    char buf[17];
    snprintf(buf, sizeof(buf), "Sending Digit: %d", digit);
    lcdPrintLine(1, buf);

    switch (currentPlatform) {
      case PLAT_BALLY_MPU35:
      case PLAT_STERN_MPU200:
        busWrite(0x0090, (uint8_t)(digit & 0x0F));
        busWrite(0x0088, 0xFF);
        delay(150);
        busWrite(0x0088, 0x00);
        break;

      case PLAT_WMS_SYS3_7:
      case PLAT_WMS_SYS9_11:
        busWrite(0x2800, (uint8_t)(digit | (digit << 4)));
        busWrite(0x2C00, (uint8_t)(digit | (digit << 4)));
        delay(150);
        break;

      case PLAT_GOTTLIEB_SYS80:
        busWrite(0x0180, (uint8_t)(digit | (digit << 4)));
        busWrite(0x0182, 0xFF);
        delay(150);
        break;

      case PLAT_ZACCARIA_GEN1:
      case PLAT_ZACCARIA_GEN2:
        zaccariaWriteIO(true, 0x0B, digit);
        zaccariaWriteIO(false, 0x00, 0xFF);
        delay(150);
        break;

      default:
        break;
    }
    digit = (uint8_t)((digit + 1) % 10);
  }
  delay(200);
}

// ======================================================================================
// TEST 8: SWITCH MATRIX SIMULATOR & LIVE RETURN SCANNER
// ======================================================================================
void runSwitchMatrixTest() {
  initTargetPeripherals();
  uint8_t strobeCol = 0;

  while (true) {
    uint8_t retVal = 0x00;
    switch (currentPlatform) {
      case PLAT_BALLY_MPU35:
      case PLAT_STERN_MPU200:
        busWrite(0x0088, (uint8_t)(1U << strobeCol));
        delayMicroseconds(50);
        retVal = busRead(0x008A);
        break;

      case PLAT_WMS_SYS3_7:
      case PLAT_WMS_SYS9_11:
        busWrite(0x3002, (uint8_t)(1U << strobeCol));
        delayMicroseconds(50);
        retVal = busRead(0x3000);
        break;

      case PLAT_GOTTLIEB_SYS80:
        busWrite(0x0080, (uint8_t)(1U << strobeCol));
        delayMicroseconds(50);
        retVal = busRead(0x0082);
        break;

      case PLAT_ZACCARIA_GEN1:
      case PLAT_ZACCARIA_GEN2:
        zaccariaWriteIO(false, 0x00, (uint8_t)(1U << strobeCol));
        delayMicroseconds(50);
        retVal = zaccariaReadIO(true, (currentPlatform == PLAT_ZACCARIA_GEN1) ? 0x0C : 0x0E);
        break;

      default:
        break;
    }

    char line1[17], line2[17];
    snprintf(line1, sizeof(line1), "SW Strobe Col:%d", strobeCol);
    snprintf(line2, sizeof(line2), "Ret:%02X (SEL=Col)", retVal);
    lcdPrintLine(0, line1);
    lcdPrintLine(1, line2);

    Button b = readButton();
    if (b == BTN_LEFT) { delay(200); return; }
    if (b == BTN_SELECT || b == BTN_RIGHT) {
      strobeCol = (uint8_t)((strobeCol + 1) % 8);
      delay(200);
    }
    delay(80);
  }
}

// ======================================================================================
// TEST 9: EPROM CRC32 & FACTORY DATABASE LOOKUP
// ======================================================================================
uint32_t updateCRC32(uint32_t crc, uint8_t data) {
  crc ^= data;
  for (uint8_t i = 0; i < 8; i++) {
    if (crc & 1UL) crc = (crc >> 1) ^ 0xEDB88320UL;
    else crc >>= 1;
  }
  return crc;
}

void runEpromCRC() {
  busTakeControl();
  uint16_t startAddr = 0x5000;
  uint16_t length = 0x1000;
  getEpromRange(startAddr, length);

  lcdPrintLine(0, "Reading EPROM...");
  uint32_t crc = 0xFFFFFFFFUL;
  for (uint32_t i = 0; i < length; i++) {
    uint8_t b = busRead((uint16_t)(startAddr + i));
    crc = updateCRC32(crc, b);
  }
  crc ^= 0xFFFFFFFFUL;

  char matchedName[17] = "Unknown / Custom";
  for (int idx = 0; idx < ROM_DB_SIZE; idx++) {
    uint32_t dbCrc = pgm_read_dword(&romDatabase[idx].crc32);
    if (dbCrc == crc) {
      const char* namePtr = (const char*)pgm_read_ptr(&romDatabase[idx].gameName);
      strncpy_P(matchedName, namePtr, 16);
      matchedName[16] = '\0';
      break;
    }
  }

  char line1[17];
  snprintf(line1, sizeof(line1), "CRC:%08lX", crc);
  lcdPrintLine(0, line1);
  lcdPrintLine(1, matchedName);
  waitButtonPress();
}

// ======================================================================================
// TEST 10: EPROM BINARY DUMP TO MICRO-SD CARD
// ======================================================================================
void runEpromDumpSD() {
  lcdPrintLine(0, "Init SD Card...");
  if (!SD.begin(SD_CS_PIN)) {
    lcdPrintLine(1, "SD Card ERROR!");
    waitButtonPress();
    return;
  }

  busTakeControl();
  uint16_t startAddr = 0x5000;
  uint16_t length = 0x1000;
  getEpromRange(startAddr, length);

  if (SD.exists("EPROMDMP.BIN")) {
    SD.remove("EPROMDMP.BIN");
  }

  File romFile = SD.open("EPROMDMP.BIN", FILE_WRITE);
  if (!romFile) {
    lcdPrintLine(1, "File Open Fail!");
    waitButtonPress();
    return;
  }

  lcdPrintLine(0, "Dumping ROM...");
  for (uint32_t i = 0; i < length; i++) {
    uint8_t data = busRead((uint16_t)(startAddr + i));
    romFile.write(data);
    if ((i % 512) == 0) {
      char prog[17];
      snprintf(prog, sizeof(prog), "Addr: %04X", (uint16_t)(startAddr + i));
      lcdPrintLine(1, prog);
    }
  }
  romFile.close();

  lcdPrintLine(0, "Dump Complete!");
  lcdPrintLine(1, "Saved EPROMDMP");
  waitButtonPress();
}

// ======================================================================================
// MAIN SETUP & INTERACTIVE MENU LOOP
// ======================================================================================
void setup() {
  pinMode(LCD_BACKLIGHT, OUTPUT);
  digitalWrite(LCD_BACKLIGHT, HIGH);
  lcd.begin(16, 2);
  lcdPrintLine(0, "UNIVERSAL MPU");
  lcdPrintLine(1, "TESTER v2.5 PRO");
  delay(1200);
  busInitSafe();
}

void loop() {
  lcdPrintLine(0, menuNames[currentMenu]);
  lcdPrintLine(1, platformNames[currentPlatform]);

  Button b = waitButtonPress();
  if (b == BTN_DOWN || b == BTN_RIGHT) {
    currentMenu = (currentMenu + 1) % MENU_COUNT;
  } else if (b == BTN_UP || b == BTN_LEFT) {
    currentMenu = (currentMenu - 1 + MENU_COUNT) % MENU_COUNT;
  } else if (b == BTN_SELECT) {
    switch (currentMenu) {
      case MENU_SELECT_MPU:     runSelectPlatform();   break;
      case MENU_BUS_SHORT_TEST: runBusShortTest();     break;
      case MENU_CLOCK_TEST:     runClockTest();        break;
      case MENU_RAM_TEST:       runRamTest();          break;
      case MENU_LAMP_TEST:      runLampTest();         break;
      case MENU_SOLENOID_TEST:  runSolenoidTest();     break;
      case MENU_DISPLAY_TEST:   runDisplayTest();      break;
      case MENU_SWITCH_TEST:    runSwitchMatrixTest(); break;
      case MENU_EPROM_CRC:      runEpromCRC();         break;
      case MENU_EPROM_DUMP_SD:  runEpromDumpSD();      break;
      default: break;
    }
    busInitSafe();
  }
}
