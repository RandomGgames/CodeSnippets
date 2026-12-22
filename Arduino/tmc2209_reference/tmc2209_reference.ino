
/*
 * =====================================================================
 *                         TMC2209 REFERENCE
 * =====================================================================
 *
 * Controller:
 *   Arduino Nano (ATmega328P)
 *
 * Motor drivers:
 *   2x BTT TMC2209
 *
 * Libraries:
 *   TMCStepper
 *   SoftwareSerial
 *
 * COMMUNICATION:
 *   Both drivers share one SoftwareSerial UART connection.
 *   Each driver is assigned a unique hardware address.
 *
 * MOTOR CONTROL:
 *   Arduino generates STEP and DIR signals.
 *   TMC2209 controls motor current and driver operating modes.
 *
 * =====================================================================
 */

// =====================================================================
// 1. LIBRARIES
// =====================================================================

#include <Arduino.h>
#include <SoftwareSerial.h>
#include <TMCStepper.h>

// =====================================================================
// 2. HARDWARE CONFIGURATION
// =====================================================================

// ---------------------------------------------------------------------
// Motor enable
// ---------------------------------------------------------------------

// TMC2209 enable is active LOW.
//
// LOW  = Drivers enabled.
// HIGH = Drivers disabled.
//
// Both drivers share this signal.

#define MOTOR_ENABLE_PIN 5

// ---------------------------------------------------------------------
// Shared UART
// ---------------------------------------------------------------------

// Arduino SoftwareSerial pins.
//
// RX = Arduino receives data.
// TX = Arduino transmits data.
//
// Both TMC2209 drivers share this connection.

#define DRIVER_UART_RX 10
#define DRIVER_UART_TX 11

// SoftwareSerial baud rate.
//
// 19200 is a conservative starting point for an Arduino Nano.
// The original project used 115200, but SoftwareSerial can be
// unreliable at higher baud rates on an ATmega328P.
//
// Both ends must communicate at the same baud rate.

#define DRIVER_UART_BAUD 19200

// ---------------------------------------------------------------------
// TMC2209 configuration
// ---------------------------------------------------------------------

// Current sense resistor.
//
// 0.11 Ohms is common on BTT TMC2209 modules.
// Verify this against your actual module revision.

#define DRIVER_R_SENSE 0.11f

// Driver addresses.
//
// These must match the physical MS1/MS2 configuration.
//
// Driver 1: MS1 LOW, MS2 LOW
// Driver 2: MS1 HIGH, MS2 LOW

#define DRIVER_1_ADDRESS 0b00
#define DRIVER_2_ADDRESS 0b01

// Default microstep resolution.

#define DRIVER_MICROSTEPS 16

// Default motor running current in milliamps RMS.

#define DEFAULT_RUN_CURRENT 600

// Holding current as a fraction of running current.
//
// 0.30 = 30% holding current.

#define DEFAULT_HOLD_MULTIPLIER 0.30f

// ---------------------------------------------------------------------
// Motor 1 pins
// ---------------------------------------------------------------------

#define MOTOR_1_STEP_PIN 4
#define MOTOR_1_DIR_PIN 7

// ---------------------------------------------------------------------
// Motor 2 pins
// ---------------------------------------------------------------------

#define MOTOR_2_STEP_PIN 6
#define MOTOR_2_DIR_PIN 8

// =====================================================================
// 3. GENERAL SOFTWARE CONFIGURATION
// =====================================================================

// ---------------------------------------------------------------------
// STEP pulse configuration
// ---------------------------------------------------------------------

// Minimum STEP signal HIGH duration.
//
// 3 microseconds is a conservative starting point.

const uint8_t STEP_PULSE_WIDTH_US = 3;

// Time between STEP pulses.
//
// 2000 us = 500 steps per second.
//
// This example does not implement acceleration.
// Start conservatively and adjust after testing your motor.

const uint16_t STEP_INTERVAL_US = 2000;

// Number of steps used by the demonstration commands.

const uint32_t DEMO_MOVE_STEPS = 3200;

// ---------------------------------------------------------------------
// Diagnostic reporting
// ---------------------------------------------------------------------

// Automatic diagnostic reporting interval.

const unsigned long DIAGNOSTIC_INTERVAL_MS = 2000;

// =====================================================================
// 4. HARDWARE OBJECTS
// =====================================================================

// ---------------------------------------------------------------------
// Shared UART object
// ---------------------------------------------------------------------

// Both drivers use the same SoftwareSerial instance.
//
// Their hardware addresses determine which driver responds.

SoftwareSerial driverSerial(
    DRIVER_UART_RX,
    DRIVER_UART_TX);

// ---------------------------------------------------------------------
// TMC2209 driver objects
// ---------------------------------------------------------------------

TMC2209Stepper driver1(
    &driverSerial,
    DRIVER_R_SENSE,
    DRIVER_1_ADDRESS);

TMC2209Stepper driver2(
    &driverSerial,
    DRIVER_R_SENSE,
    DRIVER_2_ADDRESS);

// =====================================================================
// 5. MOTOR DATA STRUCTURE
// =====================================================================

// ---------------------------------------------------------------------
// MotorRuntime
//
// Stores the information required to generate STEP pulses.
//
// The TMC2209 does not generate these pulses itself.
// The Arduino is responsible for STEP and DIR.
// ---------------------------------------------------------------------

struct MotorRuntime {

    uint8_t stepPin;
    uint8_t directionPin;

    bool directionInverted;

    bool moving;
    bool stepPulseHigh;

    uint32_t stepsRemaining;

    uint32_t nextStepMicros;
    uint32_t pulseStartedMicros;
};

// ---------------------------------------------------------------------
// Motor runtime objects
// ---------------------------------------------------------------------

MotorRuntime motor1 = {
    MOTOR_1_STEP_PIN,
    MOTOR_1_DIR_PIN,
    false,
    false,
    false,
    0,
    0,
    0};

MotorRuntime motor2 = {
    MOTOR_2_STEP_PIN,
    MOTOR_2_DIR_PIN,
    false,
    false,
    false,
    0,
    0,
    0};

// =====================================================================
// 6. BASIC MOTOR CONTROL
// =====================================================================

// ---------------------------------------------------------------------
// enableMotors()
//
// Enables both motor drivers.
//
// The TMC2209 EN pin is active LOW.
// ---------------------------------------------------------------------

void enableMotors() {

    digitalWrite(MOTOR_ENABLE_PIN, LOW);
}

// ---------------------------------------------------------------------
// disableMotors()
//
// Disables both motor drivers.
//
// WARNING:
// Disabling the drivers removes holding torque.
// ---------------------------------------------------------------------

void disableMotors() {

    digitalWrite(MOTOR_ENABLE_PIN, HIGH);
}

// ---------------------------------------------------------------------
// setMotorDirection()
//
// Sets the physical direction signal.
//
// directionInverted can be changed independently for each motor
// to correct its physical orientation.
// ---------------------------------------------------------------------

void setMotorDirection(
    MotorRuntime &motor,
    bool forward) {

    bool directionState = forward;

    if (motor.directionInverted) {
        directionState = !directionState;
    }

    digitalWrite(
        motor.directionPin,
        directionState ? HIGH : LOW);
}

// =====================================================================
// 7. TMC2209 INITIALIZATION
// =====================================================================

// ---------------------------------------------------------------------
// initializeDriver()
//
// Configures one TMC2209 driver.
//
// This function configures the driver's internal settings.
//
// It does not configure the Arduino STEP/DIR pins.
// ---------------------------------------------------------------------

void initializeDriver(
    TMC2209Stepper &driver,
    uint16_t runCurrent,
    float holdMultiplier) {

    // Initialize communication with the driver.

    driver.begin();

    // -------------------------------------------------------------
    // Chopper configuration
    // -------------------------------------------------------------

    // Enables the driver output stage in software.

    driver.toff(5);

    // -------------------------------------------------------------
    // Microstepping
    // -------------------------------------------------------------

    // Set the desired microstep resolution.

    driver.microsteps(DRIVER_MICROSTEPS);

    // -------------------------------------------------------------
    // Operating mode
    // -------------------------------------------------------------

    // false = StealthChop enabled.
    // true  = SpreadCycle enabled.

    driver.en_spreadCycle(false);

    // Configure automatic PWM scaling.
    // Used with StealthChop.

    driver.pwm_autoscale(true);

    // -------------------------------------------------------------
    // Motor current
    // -------------------------------------------------------------

    // Configure RMS running current and holding current multiplier.

    driver.rms_current(
        runCurrent,
        holdMultiplier);

    // -------------------------------------------------------------
    // Holding current behavior
    // -------------------------------------------------------------

    // Delay before transitioning to holding current.

    driver.iholddelay(10);

    // Power-down delay.

    driver.TPOWERDOWN(2);
}

// =====================================================================
// 8. MOTOR INITIALIZATION
// =====================================================================

// ---------------------------------------------------------------------
// initializeMotor()
//
// Configures the Arduino STEP/DIR pins.
//
// This function does not configure the TMC2209 itself.
// ---------------------------------------------------------------------

void initializeMotor(
    MotorRuntime &motor) {

    pinMode(motor.stepPin, OUTPUT);
    pinMode(motor.directionPin, OUTPUT);

    digitalWrite(motor.stepPin, LOW);
    digitalWrite(motor.directionPin, LOW);

    motor.moving = false;
    motor.stepPulseHigh = false;

    motor.stepsRemaining = 0;

    motor.nextStepMicros = 0;
    motor.pulseStartedMicros = 0;
}

// =====================================================================
// 9. STARTING MOVEMENTS
// =====================================================================

// ---------------------------------------------------------------------
// startMotor()
//
// Starts a fixed-distance movement.
//
// forward:
//   true  = Forward
//   false = Reverse
//
// steps:
//   Number of STEP pulses to generate.
//
// The movement is non-blocking. The actual pulses are generated
// by updateMotor() in the main loop.
// ---------------------------------------------------------------------

void startMotor(
    MotorRuntime &motor,
    bool forward,
    uint32_t steps) {

    // Do not replace an active movement.

    if (motor.moving) {
        return;
    }

    if (steps == 0) {
        return;
    }

    // Set direction before generating STEP pulses.

    setMotorDirection(motor, forward);

    // Allow the direction signal to settle.

    delayMicroseconds(5);

    // Initialize movement bookkeeping.

    motor.stepsRemaining = steps;

    motor.stepPulseHigh = false;

    motor.nextStepMicros = micros() + 10;

    motor.moving = true;

    // Enable the drivers.

    enableMotors();
}

// =====================================================================
// 10. STOPPING MOVEMENTS
// =====================================================================

// ---------------------------------------------------------------------
// stopMotor()
//
// Immediately stops generating STEP pulses.
//
// This does not perform controlled deceleration.
// ---------------------------------------------------------------------

void stopMotor(
    MotorRuntime &motor) {

    motor.moving = false;

    motor.stepsRemaining = 0;

    if (motor.stepPulseHigh) {

        digitalWrite(motor.stepPin, LOW);

        motor.stepPulseHigh = false;
    }
}

// ---------------------------------------------------------------------
// stopAllMotors()
//
// Stops both motors.
// ---------------------------------------------------------------------

void stopAllMotors() {

    stopMotor(motor1);
    stopMotor(motor2);
}

// =====================================================================
// 11. STEP PULSE GENERATION
// =====================================================================

// ---------------------------------------------------------------------
// updateMotor()
//
// Generates STEP pulses for one motor.
//
// This function should be called continuously from loop().
//
// It uses micros() rather than delay() so that multiple motors
// can generate pulses independently.
//
// The TMC2209 only receives the STEP pulses. It does not determine
// the movement distance or speed.
// ---------------------------------------------------------------------

void updateMotor(
    MotorRuntime &motor) {

    if (!motor.moving) {
        return;
    }

    uint32_t now = micros();

    // -------------------------------------------------------------
    // Handle the end of a STEP pulse
    // -------------------------------------------------------------

    if (motor.stepPulseHigh) {

        if (
            (uint32_t)(now - motor.pulseStartedMicros) >= STEP_PULSE_WIDTH_US) {

            digitalWrite(motor.stepPin, LOW);

            motor.stepPulseHigh = false;

            // Check whether the movement is complete.

            if (motor.stepsRemaining == 0) {

                motor.moving = false;

                return;
            }

            // Schedule the next STEP pulse.

            motor.nextStepMicros =
                now + STEP_INTERVAL_US;
        }

        return;
    }

    // -------------------------------------------------------------
    // Generate the next STEP pulse
    // -------------------------------------------------------------

    if ((int32_t)(now - motor.nextStepMicros) >= 0) {

        digitalWrite(motor.stepPin, HIGH);

        motor.stepPulseHigh = true;

        motor.pulseStartedMicros = now;

        motor.stepsRemaining--;
    }
}

// =====================================================================
// 12. TMC2209 DIAGNOSTICS
// =====================================================================

// ---------------------------------------------------------------------
// printDriverDiagnostics()
//
// Reads useful diagnostic information from one TMC2209.
//
// These reads require working UART communication in both directions.
// ---------------------------------------------------------------------

void printDriverDiagnostics(
    TMC2209Stepper &driver,
    const char *driverName) {

    Serial.println();

    Serial.println(F("--------------------------------"));
    Serial.print(F("Diagnostics: "));
    Serial.println(driverName);
    Serial.println(F("--------------------------------"));

    // -------------------------------------------------------------
    // Driver version
    // -------------------------------------------------------------

    Serial.print(F("Version: 0x"));

    Serial.println(driver.version(), HEX);

    // -------------------------------------------------------------
    // Global status register
    // -------------------------------------------------------------

    Serial.print(F("GSTAT: 0x"));

    Serial.println(driver.GSTAT(), HEX);

    // -------------------------------------------------------------
    // Driver status register
    // -------------------------------------------------------------

    Serial.print(F("DRV_STATUS: 0x"));

    Serial.println(driver.DRV_STATUS(), HEX);

    // -------------------------------------------------------------
    // Actual current scale
    // -------------------------------------------------------------

    Serial.print(F("Actual current scale: "));

    Serial.println(driver.cs_actual());

    // -------------------------------------------------------------
    // Thermal warnings
    // -------------------------------------------------------------

    Serial.print(F("Overtemperature warning: "));

    Serial.println(
        driver.otpw() ? F("YES") : F("NO"));

    Serial.print(F("Overtemperature shutdown: "));

    Serial.println(
        driver.ot() ? F("YES") : F("NO"));

    Serial.println(F("--------------------------------"));
}

// ---------------------------------------------------------------------
// printAllDiagnostics()
//
// Prints diagnostic information for both drivers.
// ---------------------------------------------------------------------

void printAllDiagnostics() {

    printDriverDiagnostics(
        driver1,
        "Driver 1");

    printDriverDiagnostics(
        driver2,
        "Driver 2");

    Serial.println();
}

// =====================================================================
// 13. SERIAL COMMAND INTERFACE
// =====================================================================

// ---------------------------------------------------------------------
// printHelp()
//
// Displays the available serial commands.
// ---------------------------------------------------------------------

void printHelp() {

    Serial.println();

    Serial.println(F("TMC2209 Reference Commands"));

    Serial.println(F("--------------------------"));

    Serial.println(F("1 = Move motor 1 forward"));
    Serial.println(F("2 = Move motor 2 forward"));

    Serial.println(F("f = Move both motors forward"));
    Serial.println(F("r = Move both motors reverse"));

    Serial.println(F("s = Stop all movement"));

    Serial.println(F("d = Print driver diagnostics"));

    Serial.println(F("? = Display this help"));

    Serial.println();
}

// ---------------------------------------------------------------------
// processSerialCommands()
//
// Processes commands received through the USB serial connection.
// ---------------------------------------------------------------------

void processSerialCommands() {

    while (Serial.available() > 0) {

        char command = Serial.read();

        switch (command) {

            // -----------------------------------------------------
            // Motor 1 forward
            // -----------------------------------------------------

        case '1':

            startMotor(
                motor1,
                true,
                DEMO_MOVE_STEPS);

            Serial.println(F("Motor 1 forward"));

            break;

            // -----------------------------------------------------
            // Motor 2 forward
            // -----------------------------------------------------

        case '2':

            startMotor(
                motor2,
                true,
                DEMO_MOVE_STEPS);

            Serial.println(F("Motor 2 forward"));

            break;

            // -----------------------------------------------------
            // Both motors forward
            // -----------------------------------------------------

        case 'f':

            startMotor(
                motor1,
                true,
                DEMO_MOVE_STEPS);

            startMotor(
                motor2,
                true,
                DEMO_MOVE_STEPS);

            Serial.println(F("Both motors forward"));

            break;

            // -----------------------------------------------------
            // Both motors reverse
            // -----------------------------------------------------

        case 'r':

            startMotor(
                motor1,
                false,
                DEMO_MOVE_STEPS);

            startMotor(
                motor2,
                false,
                DEMO_MOVE_STEPS);

            Serial.println(F("Both motors reverse"));

            break;

            // -----------------------------------------------------
            // Stop
            // -----------------------------------------------------

        case 's':

            stopAllMotors();

            Serial.println(F("Movement stopped"));

            break;

            // -----------------------------------------------------
            // Diagnostics
            // -----------------------------------------------------

        case 'd':

            printAllDiagnostics();

            break;

            // -----------------------------------------------------
            // Help
            // -----------------------------------------------------

        case '?':

            printHelp();

            break;
        }
    }
}

// =====================================================================
// 14. SETUP
// =====================================================================

// ---------------------------------------------------------------------
// setup()
//
// Runs once when the Arduino powers on or resets.
//
// Initialization order:
//
//   1. Start USB serial.
//   2. Configure motor enable.
//   3. Initialize STEP/DIR pins.
//   4. Initialize UART communication.
//   5. Initialize both TMC2209 drivers.
//   6. Display available commands.
// ---------------------------------------------------------------------

void setup() {

    // -------------------------------------------------------------
    // USB serial
    // -------------------------------------------------------------

    Serial.begin(115200);

    Serial.println();

    Serial.println(F("=============================="));
    Serial.println(F("     TMC2209 REFERENCE"));
    Serial.println(F("=============================="));

    // -------------------------------------------------------------
    // Motor enable
    // -------------------------------------------------------------

    pinMode(MOTOR_ENABLE_PIN, OUTPUT);

    // Keep drivers disabled during initialization.

    disableMotors();

    // -------------------------------------------------------------
    // Motor pins
    // -------------------------------------------------------------

    initializeMotor(motor1);

    initializeMotor(motor2);

    // -------------------------------------------------------------
    // UART initialization
    // -------------------------------------------------------------

    driverSerial.begin(DRIVER_UART_BAUD);

    // -------------------------------------------------------------
    // Driver initialization
    // -------------------------------------------------------------

    Serial.println(F("Initializing TMC2209 drivers..."));

    initializeDriver(
        driver1,
        DEFAULT_RUN_CURRENT,
        DEFAULT_HOLD_MULTIPLIER);

    initializeDriver(
        driver2,
        DEFAULT_RUN_CURRENT,
        DEFAULT_HOLD_MULTIPLIER);

    // -------------------------------------------------------------
    // Initialization complete
    // -------------------------------------------------------------

    Serial.println(F("Driver initialization complete."));

    printHelp();

    printAllDiagnostics();
}

// =====================================================================
// 15. MAIN LOOP
// =====================================================================

// ---------------------------------------------------------------------
// loop()
//
// Runs continuously after setup().
//
// No blocking movement delays are used.
// Both motors are serviced independently.
// ---------------------------------------------------------------------

void loop() {

    // -------------------------------------------------------------
    // Update motor movement
    // -------------------------------------------------------------

    updateMotor(motor1);

    updateMotor(motor2);

    // -------------------------------------------------------------
    // Process serial commands
    // -------------------------------------------------------------

    processSerialCommands();

    // -------------------------------------------------------------
    // Automatic diagnostic reporting
    //
    // Only read the drivers while both motors are stopped.
    // UART communication can otherwise interrupt STEP timing.
    // -------------------------------------------------------------

    static unsigned long lastDiagnosticTime = 0;

    unsigned long now = millis();

    if (
        !motor1.moving &&
        !motor2.moving &&
        (now - lastDiagnosticTime >= DIAGNOSTIC_INTERVAL_MS)) {

        lastDiagnosticTime = now;

        printAllDiagnostics();
    }
}
