
/*
  Arduino Nano (ATmega328P) + SSD1306 OLED Display

  Hardware:
    Arduino Nano
    SSD1306 128x32 I2C OLED display

  Wiring:
    OLED VCC -> Arduino 5V*
    OLED GND -> Arduino GND
    OLED SDA -> Arduino A4
    OLED SCL -> Arduino A5

  *Check your OLED module's voltage requirements before connecting it.

  Notes:
    - A4 and A5 are the hardware I2C pins on the ATmega328P.
    - The typical SSD1306 I2C address is 0x3C. Some modules use 0x3D.
    - OLED_RESET is -1 because this module does not use a dedicated reset pin.
    - Adafruit_GFX provides the graphics and text functions.
    - Adafruit_SSD1306 handles communication with the display.
    - The display library maintains a framebuffer in RAM.
      Drawing commands modify this buffer; display() transfers it to the OLED.
    - A 128x32 monochrome framebuffer uses 512 bytes of RAM.
    - Lower contrast reduces pixel drive current and can help reduce OLED aging.
    - The optional display timeout turns the OLED off after a period without
      activity. Call notifyOledDisplay1Activity() when an interaction occurs
      to reset the timer and wake the display.

  Libraries:
    Adafruit GFX Library
    Adafruit SSD1306
*/

#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Arduino.h>
#include <Wire.h>

// -----------------------------------------------------------------------------
// Configuration
// -----------------------------------------------------------------------------

// OLED DISPLAY SETTINGS
constexpr int16_t OLED_DISPLAY1_SCREEN_WIDTH = 128;
constexpr int16_t OLED_DISPLAY1_SCREEN_HEIGHT = 32;
constexpr int8_t OLED_DISPLAY1_RESET_PIN = -1;
constexpr uint8_t OLED_DISPLAY1_I2C_ADDRESS = 0x3C;
constexpr uint8_t OLED_DISPLAY1_CONTRAST = 40;

// DISPLAY TIMING SETTINGS
constexpr unsigned long OLED_DISPLAY1_UPDATE_INTERVAL_MS = 1000;

// Set to 0 to disable the display timeout.
// Example: 60000 turns the display off after 60 seconds without activity.
constexpr unsigned long OLED_DISPLAY1_TIMEOUT_MS = 0;

// -----------------------------------------------------------------------------
// Init Variables
// -----------------------------------------------------------------------------

Adafruit_SSD1306 oledDisplay1(
    OLED_DISPLAY1_SCREEN_WIDTH,
    OLED_DISPLAY1_SCREEN_HEIGHT,
    &Wire,
    OLED_DISPLAY1_RESET_PIN);

unsigned long oledDisplay1LastUpdateMs = 0;
unsigned long oledDisplay1LastActivityMs = 0;
unsigned long oledDisplay1Counter = 0;

bool oledDisplay1IsOn = false;

// -----------------------------------------------------------------------------
// Setup
// -----------------------------------------------------------------------------

void setup() {
    Serial.begin(115200);

    if (!initializeOledDisplay1()) {
        Serial.println(F("OLED display initialization failed."));
        while (true)
            ;
    }

    showOledDisplay1StartupMessage();

    const unsigned long currentMillis = millis();
    oledDisplay1LastUpdateMs = currentMillis;
    oledDisplay1LastActivityMs = currentMillis;
}

// -----------------------------------------------------------------------------
// Main Loop
// -----------------------------------------------------------------------------

void loop() {
    const unsigned long currentMillis = millis();

    // Check whether the display timeout has elapsed.
    if (OLED_DISPLAY1_TIMEOUT_MS > 0 &&
        oledDisplay1IsOn &&
        currentMillis - oledDisplay1LastActivityMs >= OLED_DISPLAY1_TIMEOUT_MS) {
        turnOffOledDisplay1();
    }

    // Update the display at the configured interval.
    if (currentMillis - oledDisplay1LastUpdateMs >= OLED_DISPLAY1_UPDATE_INTERVAL_MS) {
        oledDisplay1LastUpdateMs = currentMillis;
        oledDisplay1Counter++;

        if (oledDisplay1IsOn) {
            updateOledDisplay1(currentMillis);
        }
    }

    // Example:
    // Call notifyOledDisplay1Activity() when a button is pressed
    // or another user interaction occurs.
}

// -----------------------------------------------------------------------------
// OLED Initialization
// -----------------------------------------------------------------------------

/**
 * Initialize the OLED display.
 *
 * Returns:
 *   true if the display was initialized successfully.
 *   false if initialization failed.
 */
bool initializeOledDisplay1() {
    if (!oledDisplay1.begin(
            SSD1306_SWITCHCAPVCC,
            OLED_DISPLAY1_I2C_ADDRESS)) {
        return false;
    }

    // Configure display contrast.
    oledDisplay1.ssd1306_command(SSD1306_SETCONTRAST);
    oledDisplay1.ssd1306_command(OLED_DISPLAY1_CONTRAST);

    oledDisplay1.clearDisplay();
    oledDisplay1.setTextColor(SSD1306_WHITE);

    oledDisplay1IsOn = true;

    return true;
}

// -----------------------------------------------------------------------------
// OLED Startup Message
// -----------------------------------------------------------------------------

/**
 * Display a startup message.
 *
 * Clears the framebuffer, writes the startup text, and transfers
 * the updated framebuffer to the OLED.
 */
void showOledDisplay1StartupMessage() {
    oledDisplay1.clearDisplay();
    oledDisplay1.setTextSize(1);
    oledDisplay1.setCursor(0, 0);

    oledDisplay1.println(F("OLED Display 1"));
    oledDisplay1.println(F("Initialization OK"));
    oledDisplay1.println(F("Starting..."));

    oledDisplay1.display();
}

// -----------------------------------------------------------------------------
// OLED Display Update
// -----------------------------------------------------------------------------

/**
 * Update the OLED display with the current uptime and counter.
 *
 * Parameters:
 *   currentMillis - Current millis() value, in milliseconds.
 *
 * Clears the framebuffer, draws the updated information, and
 * transfers the framebuffer to the OLED.
 */
void updateOledDisplay1(unsigned long currentMillis) {
    const unsigned long uptimeSeconds = currentMillis / 1000UL;

    oledDisplay1.clearDisplay();
    oledDisplay1.setTextSize(1);
    oledDisplay1.setCursor(0, 0);

    oledDisplay1.println(F("OLED Display 1"));

    oledDisplay1.print(F("Uptime: "));
    oledDisplay1.print(uptimeSeconds);
    oledDisplay1.println(F(" s"));

    oledDisplay1.print(F("Counter: "));
    oledDisplay1.println(oledDisplay1Counter);

    oledDisplay1.display();
}

// -----------------------------------------------------------------------------
// OLED Display Power Control
// -----------------------------------------------------------------------------

/**
 * Turn off the OLED display.
 *
 * The framebuffer remains in memory, but the OLED stops displaying it.
 */
void turnOffOledDisplay1() {
    if (!oledDisplay1IsOn) {
        return;
    }

    oledDisplay1.ssd1306_command(SSD1306_DISPLAYOFF);
    oledDisplay1IsOn = false;
}

/**
 * Turn on the OLED display.
 *
 * The existing framebuffer is displayed again.
 */
void turnOnOledDisplay1() {
    if (oledDisplay1IsOn) {
        return;
    }

    oledDisplay1.ssd1306_command(SSD1306_DISPLAYON);
    oledDisplay1IsOn = true;
}

/**
 * Notify the display that an activity or interaction occurred.
 *
 * Resets the inactivity timer and wakes the display if it is off.
 * Call this function from button handlers, sensor event handlers,
 * or other code that represents user activity.
 */
void notifyOledDisplay1Activity() {
    oledDisplay1LastActivityMs = millis();

    if (!oledDisplay1IsOn) {
        turnOnOledDisplay1();
        updateOledDisplay1(oledDisplay1LastActivityMs);
    }
}
