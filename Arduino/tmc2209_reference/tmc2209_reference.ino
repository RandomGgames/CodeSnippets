
/*
Arduino Nano - TMC2209 Stepper Motor Example Script

What this script does:
  This sketch allows control of a motor using TMC2209 stepper driver(s).

  Hardware:
  - Arduino Nano (ATmega328P)
  - TMC2209 Stepper Driver
  - 4 wire stepper motor
  - External power supply

  Wiring:
    TODO

  Calibration:
    TODO
*/

// ============================================================
// Libraries
// ============================================================

#include <Arduino.h>
#include <SoftwareSerial.h>
#include <TMCStepper.h>
#include <math.h>

// ============================================================
// Configuration
// ============================================================

// All TMC2209 drivers share this UART connection. Each driver must have a unique UART address.
#define DRIVER_UART_RX_PIN 10
#define DRIVER_UART_TX_PIN 11
#define DRIVER_UART_BAUDRATE 9600

// STEP pulse HIGH duration in microseconds. Check the TMC2209 datasheet and driver module requirements.
#define STEP_PULSE_WIDTH_US 3

// Minimum time between consecutive STEP events, in microseconds.
// This limits the maximum step generation rate.
#define MIN_STEP_INTERVAL_US 500UL

// Use NO_PIN when an optional hardware pin is not connected.
const uint8_t NO_PIN = 255;

const float R_SENSE = 0.11f; // Sense resistor in ohms. Check your driver module.
SoftwareSerial driverSerial(DRIVER_UART_RX_PIN, DRIVER_UART_TX_PIN);

// ============================================================
// Structures
// ============================================================

// Motor
struct Motor {
    // Configuration
    const char *name; // Motor/axis name. Used for identification.

    uint8_t uartAddress; // TMC2209 UART address (0-3)

    uint8_t stepPin;      // STEP signal
    uint8_t dirPin;       // DIR signal
    bool invertDirection; // Reverse motor direction

    uint8_t enablePin;        // EN signal
    bool startCoilsEnergized; // Enable motor outputs at startup
    bool invertEnable;        // true = LOW enables driver

    uint16_t runCurrent_mA; // Motor run current in milliamps
    uint16_t microsteps;    // Microstep resolution
    float holdMultiplier;   // Hold current as fraction of run current

    float stepsPerUnit; // STEP pulses per degree, mm, etc.

    bool softLimitsEnabled; // Enable position limits
    float minPosition;      // Minimum permitted positions
    float maxPosition;      // Maximum permitted position

    float maxSpeed;     // Maximum speed (units/second)
    float acceleration; // Acceleration (units/second^2)

    bool axisCanBeHomed;           // Allows homing
    uint8_t homePin;               // Home switch (NO_PIN if unused)
    uint8_t homeInputMode;         // INPUT or INPUT_PULLUP
    uint8_t homeSensorActiveState; // LOW or HIGH
    int8_t homingDirection;        // -1 for negative, +1 for positive
    float homingFastSpeed;         // Initial fast speed towards home switch
    float homingBackoffDistance;   // Distance to back off the home switch
    float homingSlowSpeed;         // Slower speed for accurate switch detection
    float homePosition;            // Position assigned after successful homing
    float homingMaxTravelDistance; // Maximum permitted homing travel
    uint32_t homingTimeout_ms;     // Maximum time allowed for homing

    // VARIABLES FOR SCRIPT TO USE
    // Runtime State.
    bool coilsEnergized; // Current driver enable state. Should init to false.
    bool positionKnown;  // Whether the current position is known. Should init to false.
    bool moving;         // Whether the motor is currently moving. Should init to false.
    bool moveRequested;  // Whether a movement has been requested.
    bool fault;          // Whether the motor has encountered an error. Should init to false.

    int32_t currentPositionSteps; // Current commanded position in steps. Should init to 0.
    int32_t targetPositionSteps;  // Target position in steps. Should init to 0.

    // Homing state
    bool isHoming;                    // Whether a homing operation is currently active. Should init to false.
    bool isHomingFast;                // Whether the current homing sequence is perfoming the fast approach. Should init to false.
    bool isHomingBackoff;             // Whether the current homing sequence is perfoming the backoff after initial fast home was triggered. Should init to false.
    bool isHomingSlow;                // Whether the current homing sequence is perfoming the slow approach. Should init to false.
    uint32_t homingStartTime_ms;      // Time homing started. Should init to 0.
    int32_t homingStartPositionSteps; // Position when homing started. Should init to 0.
    bool homingSucceeded;             // Whether homing completed successfully. Should init to false.
    bool homingFailed;                // Whether homing failed. Should init to false.

    // Homing scheduler state
    bool homingMotionComplete;       // Whether this motor has finished its physical homing sequence.
    uint32_t homingPhaseSteps;       // Steps completed in the current homing phase.
    uint32_t homingBackoffSteps;     // Total steps required for the backoff.
    uint32_t homingTotalTravelSteps; // Total steps traveled during the entire homing operation.
    uint32_t homingMaxTravelSteps;   // Maximum permitted accumulated travel in steps.
    uint32_t homingNextStepTime_us;  // Scheduled time of the next STEP event.

    float homingCurrentSpeed;   // Current speed limit for the active homing phase.
    int8_t homingStepDirection; // Current logical direction of homing movement.

    // Movement scheduler state
    uint32_t moveStepsRequired;    // Total number of steps required for the current movement.
    uint32_t moveNextStep;         // Index of the next step to execute.
    uint32_t moveNextEventTime_us; // Scheduled time offset of the next STEP event.

    float moveDistance;             // Total movement distance in configured units.
    float moveDirection;            // Logical movement direction (+1 or -1).
    float moveAccelerationTime;     // Time spent accelerating.
    float moveCruiseTime;           // Time spent at constant speed.
    float movePeakSpeed;            // Calculated peak movement speed.
    float moveAccelerationDistance; // Distance covered during acceleration.
};

struct MoveTarget {
    Motor *motor;
    float position;
};

// Explicit template prototypes.
// These prevent the Arduino preprocessor from generating them incorrectly.
template <size_t count>
bool home(Motor *const (&selectedMotors)[count], bool do_fast, bool do_slow);

template <size_t count>
bool move(const MoveTarget (&targets)[count], float feedRate, bool relative);

// ============================================================
// Motor Instances / Definitions
// ============================================================

Motor motors[] = {
    {
        "Motor 1",              // name
        0,                      // uartAddress
        2,                      // stepPin
        3,                      // dirPin
        false,                  // invertDirection
        4,                      // enablePin
        true,                   // startCoilsEnergized
        true,                   // invertEnable
        800,                    // runCurrent_mA
        16,                     // microsteps
        0.5,                    // holdMultiplier
        (200.0 * 16.0) / 360.0, // stepsPerUnit (currently set to 8.889 steps/1 degree)
        true,                   // softLimitsEnabled
        0.0,                    // minPosition
        360.0,                  // maxPosition
        360,                    // maxSpeed
        360,                    // acceleration
        true,                   // axisCanBeHomed
        5,                      // homePin
        INPUT_PULLUP,           // homeInputMode
        LOW,                    // homeSensorActiveState
        -1,                     // homingDirection
        20.0,                   // homingFastSpeed
        5.0,                    // homingBackoffDistance
        5.0,                    // homingSlowSpeed
        0.0,                    // homePosition
        220.0,                  // homingMaxTravelDistance
        30000,                  // homingTimeout_ms
    },
    {
        "Motor 2",              // name
        1,                      // uartAddress
        6,                      // stepPin
        7,                      // dirPin
        false,                  // invertDirection
        8,                      // enablePin
        true,                   // startCoilsEnergized
        true,                   // invertEnable
        800,                    // runCurrent_mA
        16,                     // microsteps
        0.5,                    // holdMultiplier
        (200.0 * 16.0) / 360.0, // stepsPerUnit (currently set to 8.889 steps/1 degree)
        true,                   // softLimitsEnabled
        0.0,                    // minPosition
        360.0,                  // maxPosition
        180,                    // maxSpeed
        90,                     // acceleration
        true,                   // axisCanBeHomed
        9,                      // homePin
        INPUT_PULLUP,           // homeInputMode
        LOW,                    // homeSensorActiveState
        -1,                     // homingDirection
        40.0,                   // homingFastSpeed
        3.0,                    // homingBackoffDistance
        10.0,                   // homingSlowSpeed
        0.0,                    // homePosition
        380.0,                  // homingMaxTravelDistance
        30000,                  // homingTimeout_ms
    }};

// Automatically calculate the number of motors defined above.
const uint8_t MOTOR_COUNT = sizeof(motors) / sizeof(motors[0]);

// ============================================================
// Initialization
// ============================================================

// Disable all motors, then report the error every second forever.
void fatalError(const char *message) {
    for (uint8_t i = 0; i < MOTOR_COUNT; i++) {
        if (motors[i].enablePin != NO_PIN) {
            digitalWrite(motors[i].enablePin, motors[i].invertEnable ? HIGH : LOW);
        }
        motors[i].coilsEnergized = false;
        motors[i].fault = true;
    }

    while (true) {
        Serial.println(message);
        delay(1000);
    }
}

// Set up pins, initialize drivers, and establish initial software states.
void initMotors() {
    driverSerial.begin(DRIVER_UART_BAUDRATE);

    for (uint8_t i = 0; i < MOTOR_COUNT; i++) {
        Motor &motor = motors[i];

        // Configure motor pins.
        digitalWrite(motor.stepPin, LOW);
        pinMode(motor.stepPin, OUTPUT);

        pinMode(motor.dirPin, OUTPUT);

        if (motor.enablePin != NO_PIN) {
            digitalWrite(
                motor.enablePin,
                motor.invertEnable ? HIGH : LOW);

            pinMode(motor.enablePin, OUTPUT);
        }

        // Configure the home switch.
        if (motor.axisCanBeHomed && motor.homePin != NO_PIN) {
            pinMode(motor.homePin, motor.homeInputMode);
        }

        // Initialize motor software states.
        motor.coilsEnergized = false;
        motor.positionKnown = false;
        motor.moving = false;
        motor.moveRequested = false;
        motor.fault = false;

        motor.currentPositionSteps = 0;
        motor.targetPositionSteps = 0;

        // Homing state.
        motor.isHoming = false;
        motor.isHomingFast = false;
        motor.isHomingBackoff = false;
        motor.isHomingSlow = false;

        motor.homingStartTime_ms = 0;
        motor.homingStartPositionSteps = 0;

        motor.homingSucceeded = false;
        motor.homingFailed = false;

        // Homing scheduler state.
        motor.homingMotionComplete = false;
        motor.homingPhaseSteps = 0;
        motor.homingBackoffSteps = 0;
        motor.homingTotalTravelSteps = 0;
        motor.homingMaxTravelSteps = 0;
        motor.homingNextStepTime_us = 0;

        motor.homingCurrentSpeed = 0.0f;
        motor.homingStepDirection = 0;

        // Movement scheduler state.
        motor.moveStepsRequired = 0;
        motor.moveNextStep = 0;
        motor.moveNextEventTime_us = 0;

        motor.moveDistance = 0.0f;
        motor.moveDirection = 0.0f;
        motor.moveAccelerationTime = 0.0f;
        motor.moveCruiseTime = 0.0f;
        motor.movePeakSpeed = 0.0f;
        motor.moveAccelerationDistance = 0.0f;

        // Initialize the TMC2209 driver.
        TMC2209Stepper driver(
            &driverSerial,
            R_SENSE,
            motor.uartAddress);

        driver.begin();
        driver.pdn_disable(true);
        driver.mstep_reg_select(true);
        driver.I_scale_analog(false);
        driver.toff(4);
        driver.rms_current(motor.runCurrent_mA, motor.holdMultiplier);
        driver.microsteps(motor.microsteps);

        // Verify driver communication.
        if (driver.test_connection() != 0) {
            char message[64];

            snprintf_P(
                message,
                sizeof(message),
                PSTR("%s failed due to: driver not responding"),
                motor.name);

            fatalError(message);
        }

        // Energize the motor coils if configured to do so.
        if (motor.startCoilsEnergized) {

            if (motor.enablePin != NO_PIN) {
                digitalWrite(
                    motor.enablePin,
                    motor.invertEnable ? LOW : HIGH);
            }

            motor.coilsEnergized = true;
        }
    }
}

// Coordinated, blocking homing operation.
// Each motor homes independently while sharing one scheduler.
template <size_t count>
bool home(Motor *const (&selectedMotors)[count], bool do_fast, bool do_slow) {

    // ========================================================
    // 1. Validate the homing request
    // ========================================================

    if (count == 0 || count > MOTOR_COUNT || (!do_fast && !do_slow))
        return false;

    // --------------------------------------------------------
    // Validate all pointers before using them.
    //
    // This must happen before failHoming() is allowed to
    // dereference selectedMotors.
    // --------------------------------------------------------

    for (size_t i = 0; i < count; i++) {

        Motor *m = selectedMotors[i];

        bool valid = false;

        for (uint8_t j = 0; j < MOTOR_COUNT; j++) {
            if (m == &motors[j]) {
                valid = true;
                break;
            }
        }

        if (!valid)
            return false;

        // Prevent duplicate motors.
        for (size_t j = 0; j < i; j++) {
            if (selectedMotors[j] == m)
                return false;
        }
    }

    // Used to stop selected motors before entering fatalError().
    auto failHoming = [&](Motor *failedMotor, const char *message) {
        for (size_t i = 0; i < count; i++) {

            Motor *m = selectedMotors[i];

            m->isHoming = false;
            m->isHomingFast = false;
            m->isHomingBackoff = false;
            m->isHomingSlow = false;

            m->moving = false;
            m->homingMotionComplete = false;

            if (m == failedMotor)
                m->homingFailed = true;
        }

        fatalError(message);
    };

    // ========================================================
    // 2. Validate selected motors and prepare their state
    // ========================================================

    for (size_t i = 0; i < count; i++) {

        Motor *m = selectedMotors[i];

        // ----------------------------------------------------
        // Verify that the motor is ready to home
        // ----------------------------------------------------

        if (!m->axisCanBeHomed ||
            m->homePin == NO_PIN ||
            !m->coilsEnergized ||
            m->moving ||
            m->isHoming ||
            m->fault)
            failHoming(m, "Invalid motor state for homing!");

        // ----------------------------------------------------
        // Verify homing configuration
        // ----------------------------------------------------

        if (!(m->stepsPerUnit > 0.0f) ||
            !isfinite(m->stepsPerUnit) ||
            !(m->acceleration > 0.0f) ||
            !isfinite(m->acceleration) ||
            (m->homingDirection != -1 &&
             m->homingDirection != 1) ||
            m->homingTimeout_ms == 0 ||
            !(m->homingMaxTravelDistance > 0.0f) ||
            !isfinite(m->homingMaxTravelDistance))
            failHoming(m, "Invalid homing configuration!");

        if ((do_fast &&
             (!(m->homingFastSpeed > 0.0f) ||
              !isfinite(m->homingFastSpeed))) ||
            (do_slow &&
             (!(m->homingSlowSpeed > 0.0f) ||
              !isfinite(m->homingSlowSpeed))))
            failHoming(m, "Invalid homing speed!");

        if (do_fast && do_slow &&
            (!(m->homingBackoffDistance > 0.0f) ||
             !isfinite(m->homingBackoffDistance)))
            failHoming(m, "Invalid homing backoff distance!");

        // ----------------------------------------------------
        // Validate the assigned home position before movement
        // ----------------------------------------------------

        float homeStepsFloat =
            m->homePosition * m->stepsPerUnit;

        if (!isfinite(homeStepsFloat) ||
            homeStepsFloat < -2147483647.0f ||
            homeStepsFloat > 2147483520.0f)
            failHoming(m, "Invalid home position!");

        // ----------------------------------------------------
        // Calculate maximum permitted travel in steps
        // ----------------------------------------------------

        float maxTravelFloat =
            m->homingMaxTravelDistance * m->stepsPerUnit;

        if (!isfinite(maxTravelFloat) ||
            maxTravelFloat < 1.0f ||
            maxTravelFloat >= 2147483647.0f)
            failHoming(m, "Invalid homing travel limit!");

        // ----------------------------------------------------
        // Calculate backoff distance in whole steps
        // ----------------------------------------------------

        uint32_t backoffSteps = 0;

        if (do_fast && do_slow) {

            float backoffFloat =
                m->homingBackoffDistance * m->stepsPerUnit;

            if (!isfinite(backoffFloat) ||
                backoffFloat < 0.5f ||
                backoffFloat >= 2147483647.0f)
                failHoming(m, "Invalid homing backoff distance!");

            backoffSteps = (uint32_t)lroundf(backoffFloat);
        }

        // ----------------------------------------------------
        // The home sensor must initially be inactive
        // ----------------------------------------------------

        if (digitalRead(m->homePin) == m->homeSensorActiveState)
            failHoming(m, "Home sensor already active!");

        // ----------------------------------------------------
        // Prepare homing state
        // ----------------------------------------------------

        m->homingStartPositionSteps = m->currentPositionSteps;

        // The previous position is no longer considered reliable.
        m->positionKnown = false;

        m->isHoming = true;
        m->isHomingFast = do_fast;
        m->isHomingBackoff = false;
        m->isHomingSlow = !do_fast && do_slow;

        m->homingMotionComplete = false;

        m->homingSucceeded = false;
        m->homingFailed = false;

        m->homingStartTime_ms = millis();

        m->homingPhaseSteps = 0;
        m->homingBackoffSteps = backoffSteps;
        m->homingTotalTravelSteps = 0;
        m->homingMaxTravelSteps =
            (uint32_t)lroundf(maxTravelFloat);

        m->homingNextStepTime_us = 0;

        // Set the initial logical direction.
        m->homingStepDirection = m->homingDirection;

        // Limit homing speed to the STEP generation rate.
        float pulseSpeedLimit =
            (1000000.0f / MIN_STEP_INTERVAL_US) /
            m->stepsPerUnit;

        if (do_fast) {
            m->homingCurrentSpeed =
                min(m->homingFastSpeed, pulseSpeedLimit);
        } else {
            m->homingCurrentSpeed =
                min(m->homingSlowSpeed, pulseSpeedLimit);
        }

        m->moving = true;
    }

    // ========================================================
    // 3. Schedule the next STEP event for a motor
    // ========================================================

    auto scheduleNextStep = [&](Motor *m) {
        float stepDistance =
            1.0f / m->stepsPerUnit;

        float currentDistance =
            m->homingPhaseSteps / m->stepsPerUnit;

        float nextDistance =
            (m->homingPhaseSteps + 1) / m->stepsPerUnit;

        float previousSpeed = 0.0f;
        float nextSpeed = 0.0f;

        if (m->isHomingFast || m->isHomingSlow) {

            // SEEK:
            // Accelerate from rest, then maintain the
            // configured homing speed.

            previousSpeed = min(
                m->homingCurrentSpeed,
                sqrtf(2.0f * m->acceleration * currentDistance));

            nextSpeed = min(
                m->homingCurrentSpeed,
                sqrtf(2.0f * m->acceleration * nextDistance));

        } else if (m->isHomingBackoff) {

            // BACKOFF:
            // Accelerate from rest, then decelerate
            // toward the end of the configured distance.

            float remainingDistance =
                (m->homingBackoffSteps -
                 (m->homingPhaseSteps + 1)) /
                m->stepsPerUnit;

            previousSpeed = min(
                m->homingCurrentSpeed,
                sqrtf(2.0f * m->acceleration * currentDistance));

            nextSpeed = min(
                m->homingCurrentSpeed,
                sqrtf(2.0f * m->acceleration * nextDistance));

            if (remainingDistance >= 0.0f) {

                float decelerationSpeed =
                    sqrtf(
                        2.0f * m->acceleration * remainingDistance);

                nextSpeed = min(nextSpeed, decelerationSpeed);
            }
        }

        // Calculate average speed across the next step.
        float averageSpeed =
            (previousSpeed + nextSpeed) * 0.5f;

        if (!(averageSpeed > 0.0f) || !isfinite(averageSpeed))
            failHoming(m, "Invalid homing step timing!");

        float intervalUs =
            stepDistance / averageSpeed * 1000000.0f;

        // Enforce the minimum STEP interval.
        intervalUs = max(
            intervalUs,
            (float)MIN_STEP_INTERVAL_US);

        if (!isfinite(intervalUs) ||
            intervalUs >= 2147483647.0f)
            failHoming(m, "Invalid homing step interval!");

        m->homingNextStepTime_us =
            micros() + (uint32_t)ceilf(intervalUs);
    };

    // ========================================================
    // 4. Set initial directions and schedule first steps
    // ========================================================

    for (size_t i = 0; i < count; i++) {

        Motor *m = selectedMotors[i];

        digitalWrite(
            m->dirPin,
            (m->homingStepDirection > 0) != m->invertDirection
                ? HIGH
                : LOW);

        scheduleNextStep(m);
    }

    // Allow DIR signals to settle.
    delayMicroseconds(5);

    // ========================================================
    // 5. Run the coordinated homing scheduler
    // ========================================================

    uint8_t completedMotors = 0;

    while (completedMotors < count) {

        uint32_t now = micros();

        int32_t earliestWait = INT32_MAX;

        // ----------------------------------------------------
        // Find the next STEP event
        // ----------------------------------------------------

        for (size_t i = 0; i < count; i++) {

            Motor *m = selectedMotors[i];

            if (m->homingMotionComplete)
                continue;

            // Check the motor's individual homing timeout.
            if ((uint32_t)(millis() - m->homingStartTime_ms) >=
                m->homingTimeout_ms)
                failHoming(m, "Homing timeout!");

            // Check accumulated travel.
            if (m->homingTotalTravelSteps >=
                m->homingMaxTravelSteps)
                failHoming(m, "Homing travel limit exceeded!");

            int32_t wait =
                (int32_t)(m->homingNextStepTime_us - now);

            if (wait < earliestWait)
                earliestWait = wait;
        }

        // ----------------------------------------------------
        // Wait for the next event
        // ----------------------------------------------------

        if (earliestWait > 0) {

            uint32_t eventTime =
                now + (uint32_t)earliestWait;

            while ((int32_t)(micros() - eventTime) < 0) {
            }
        }

        // ----------------------------------------------------
        // Generate due STEP pulses
        // ----------------------------------------------------

        bool stepped[MOTOR_COUNT] = {};

        now = micros();

        for (size_t i = 0; i < count; i++) {

            Motor *m = selectedMotors[i];

            if (m->homingMotionComplete)
                continue;

            if ((int32_t)(now - m->homingNextStepTime_us) >= 0) {

                digitalWrite(m->stepPin, HIGH);
                stepped[i] = true;
            }
        }

        delayMicroseconds(STEP_PULSE_WIDTH_US);

        // ----------------------------------------------------
        // Finish STEP pulses and update motor states
        // ----------------------------------------------------

        for (size_t i = 0; i < count; i++) {

            if (!stepped[i])
                continue;

            Motor *m = selectedMotors[i];

            digitalWrite(m->stepPin, LOW);

            // Update logical commanded position.
            // invertDirection is only applied to the DIR pin.
            if ((m->homingStepDirection > 0 &&
                 m->currentPositionSteps == INT32_MAX) ||
                (m->homingStepDirection < 0 &&
                 m->currentPositionSteps == INT32_MIN))
                failHoming(m, "Homing position overflow!");

            m->currentPositionSteps += m->homingStepDirection;
            m->targetPositionSteps = m->currentPositionSteps;

            m->homingPhaseSteps++;
            m->homingTotalTravelSteps++;

            // ------------------------------------------------
            // SEEK: Check the sensor after every step
            // ------------------------------------------------

            if (m->isHomingFast || m->isHomingSlow) {

                if (digitalRead(m->homePin) ==
                    m->homeSensorActiveState) {

                    if (m->isHomingFast && do_slow) {

                        // Fast seek completed.
                        // Begin the backoff phase.

                        m->isHomingFast = false;
                        m->isHomingBackoff = true;
                        m->isHomingSlow = false;

                        m->homingPhaseSteps = 0;

                        m->homingStepDirection =
                            -m->homingDirection;

                        float pulseSpeedLimit =
                            (1000000.0f / MIN_STEP_INTERVAL_US) /
                            m->stepsPerUnit;

                        m->homingCurrentSpeed =
                            min(
                                m->homingFastSpeed,
                                pulseSpeedLimit);

                    } else {

                        // Final requested seek completed.

                        m->isHomingFast = false;
                        m->isHomingBackoff = false;
                        m->isHomingSlow = false;

                        m->homingMotionComplete = true;
                        m->moving = false;

                        completedMotors++;
                    }
                }
            }

            // ------------------------------------------------
            // BACKOFF: Move the full configured distance
            // ------------------------------------------------

            else if (m->isHomingBackoff) {

                if (m->homingPhaseSteps >=
                    m->homingBackoffSteps) {

                    // The sensor must have released.
                    if (digitalRead(m->homePin) ==
                        m->homeSensorActiveState)
                        failHoming(m, "Home sensor failed to release!");

                    // Begin the slow final approach.

                    m->isHomingBackoff = false;
                    m->isHomingSlow = true;

                    m->homingPhaseSteps = 0;

                    m->homingStepDirection =
                        m->homingDirection;

                    float pulseSpeedLimit =
                        (1000000.0f / MIN_STEP_INTERVAL_US) /
                        m->stepsPerUnit;

                    m->homingCurrentSpeed =
                        min(
                            m->homingSlowSpeed,
                            pulseSpeedLimit);
                }
            }

            // ------------------------------------------------
            // Schedule the next step if still active
            // ------------------------------------------------

            if (!m->homingMotionComplete) {

                digitalWrite(
                    m->dirPin,
                    (m->homingStepDirection > 0) !=
                            m->invertDirection
                        ? HIGH
                        : LOW);

                // Allow DIR signals to settle after a phase change.
                delayMicroseconds(5);

                scheduleNextStep(m);
            }
        }
    }

    // ========================================================
    // 6. Finalize successful homing
    // ========================================================

    for (size_t i = 0; i < count; i++) {

        Motor *m = selectedMotors[i];

        int32_t homeSteps =
            (int32_t)lroundf(
                m->homePosition * m->stepsPerUnit);

        m->currentPositionSteps = homeSteps;
        m->targetPositionSteps = homeSteps;

        m->positionKnown = true;
        m->moving = false;

        m->isHoming = false;
        m->isHomingFast = false;
        m->isHomingBackoff = false;
        m->isHomingSlow = false;

        m->homingMotionComplete = false;

        m->homingSucceeded = true;
        m->homingFailed = false;
    }

    return true;
}

// Coordinated, blocking move. feedRate is in units/second.
template <size_t count>
bool move(const MoveTarget (&targets)[count], float feedRate, bool relative) {

    // ========================================================
    // 1. Validate the movement request
    // ========================================================

    if (!(feedRate > 0.0f) || !isfinite(feedRate))
        return false;

    if (count == 0 || count > MOTOR_COUNT)
        return false;

    float duration = 0.0f;
    float requestedSpeed = feedRate;

    uint8_t farthestMotor = 0;
    float farthestDistance = 0.0f;

    // ========================================================
    // 2. Validate motors and calculate their destinations
    // ========================================================

    for (size_t i = 0; i < count; i++) {

        Motor *m = targets[i].motor;

        // Verify that the pointer refers to a configured motor.
        bool valid = false;

        for (uint8_t j = 0; j < MOTOR_COUNT; j++) {
            if (m == &motors[j]) {
                valid = true;
                break;
            }
        }

        if (!valid)
            return false;

        // Prevent duplicate motors in the same movement.
        for (size_t j = 0; j < i; j++) {
            if (targets[j].motor == m)
                return false;
        }

        // Verify that the motor is ready.
        if (!m->coilsEnergized ||
            !m->positionKnown ||
            m->moving ||
            m->isHoming ||
            m->fault)
            return false;

        // Verify movement configuration.
        if (!(m->stepsPerUnit > 0.0f) ||
            !isfinite(m->stepsPerUnit) ||
            !(m->maxSpeed > 0.0f) ||
            !isfinite(m->maxSpeed) ||
            !(m->acceleration > 0.0f) ||
            !isfinite(m->acceleration))
            return false;

        // Validate soft limits.
        if (m->softLimitsEnabled) {

            if (!isfinite(m->minPosition) ||
                !isfinite(m->maxPosition) ||
                m->minPosition > m->maxPosition)
                return false;
        }

        // ----------------------------------------------------
        // Calculate the destination in whole steps
        // ----------------------------------------------------

        float stepsFloat =
            targets[i].position * m->stepsPerUnit;

        if (!isfinite(stepsFloat) ||
            fabsf(stepsFloat) > 1000000000.0f)
            return false;

        int32_t requestedSteps =
            (int32_t)lroundf(stepsFloat);

        int64_t destinationSteps;

        if (relative) {

            destinationSteps =
                (int64_t)m->currentPositionSteps +
                requestedSteps;

        } else {

            destinationSteps = requestedSteps;
        }

        // Prevent signed integer overflow.
        if (destinationSteps < INT32_MIN ||
            destinationSteps > INT32_MAX)
            return false;

        int32_t targetSteps =
            (int32_t)destinationSteps;

        // Check the actual rounded position against soft limits.
        float actualPosition =
            targetSteps / m->stepsPerUnit;

        if (m->softLimitsEnabled &&
            (actualPosition < m->minPosition ||
             actualPosition > m->maxPosition))
            return false;

        // ----------------------------------------------------
        // Calculate the required movement distance
        // ----------------------------------------------------

        int64_t difference =
            (int64_t)targetSteps -
            m->currentPositionSteps;

        if (difference < 0)
            difference = -difference;

        if (difference > 16777216UL)
            return false;

        // Store the movement state directly in Motor.
        m->targetPositionSteps = targetSteps;
        m->moveStepsRequired = (uint32_t)difference;
        m->moveNextStep = 1;

        m->moveDistance =
            m->moveStepsRequired / m->stepsPerUnit;

        m->moveDirection =
            targetSteps > m->currentPositionSteps
                ? 1.0f
                : -1.0f;

        // Find the motor with the greatest physical travel distance.
        if (m->moveDistance > farthestDistance) {

            farthestDistance = m->moveDistance;
            farthestMotor = i;
        }
    }

    // ========================================================
    // 3. Handle movements that require no steps
    // ========================================================

    if (farthestDistance == 0.0f) {

        // The target positions have already been updated.
        // No physical movement is required.

        return true;
    }

    // ========================================================
    // 4. Calculate the initial requested movement duration
    // ========================================================

    // Limit each motor's maximum speed to the STEP generation
    // rate supported by this sketch.

    float requestedDuration = 0.0f;

    for (size_t i = 0; i < count; i++) {

        Motor *m = targets[i].motor;

        if (m->moveStepsRequired == 0)
            continue;

        float pulseSpeedLimit =
            (1000000.0f / MIN_STEP_INTERVAL_US) /
            m->stepsPerUnit;

        float speedLimit =
            min(m->maxSpeed, pulseSpeedLimit);

        // The farthest-moving motor uses feedRate as its requested speed.
        if (i == farthestMotor)
            speedLimit = min(speedLimit, requestedSpeed);

        // A triangular profile cannot reach the requested speed
        // if the movement is too short.

        float triangularSpeed =
            sqrtf(m->acceleration * m->moveDistance);

        float peakSpeed =
            min(speedLimit, triangularSpeed);

        if (!(peakSpeed > 0.0f) || !isfinite(peakSpeed))
            return false;

        // Minimum duration for this requested speed.
        //
        // Acceleration time = peakSpeed / acceleration
        // Acceleration distance = peakSpeed^2 / (2 * acceleration)
        //
        // Total duration = distance / peakSpeed + peakSpeed / acceleration

        float motorDuration =
            m->moveDistance / peakSpeed +
            peakSpeed / m->acceleration;

        if (!isfinite(motorDuration))
            return false;

        if (i == farthestMotor)
            requestedDuration = motorDuration;
    }

    if (!(requestedDuration > 0.0f) ||
        !isfinite(requestedDuration))
        return false;

    duration = requestedDuration;

    // ========================================================
    // 5. Extend the duration if another motor requires more time
    // ========================================================

    for (size_t i = 0; i < count; i++) {

        Motor *m = targets[i].motor;

        if (m->moveStepsRequired == 0)
            continue;

        float pulseSpeedLimit =
            (1000000.0f / MIN_STEP_INTERVAL_US) /
            m->stepsPerUnit;

        float speedLimit =
            min(m->maxSpeed, pulseSpeedLimit);

        // Calculate the minimum duration using this motor's
        // own acceleration and maximum permitted speed.

        float triangularSpeed =
            sqrtf(m->acceleration * m->moveDistance);

        float peakSpeed =
            min(speedLimit, triangularSpeed);

        float minimumDuration =
            m->moveDistance / peakSpeed +
            peakSpeed / m->acceleration;

        if (!isfinite(minimumDuration))
            return false;

        if (minimumDuration > duration)
            duration = minimumDuration;
    }

    if (!(duration > 0.0f) || !isfinite(duration))
        return false;

    // micros() comparisons are only safe for intervals shorter
    // than approximately 35.8 minutes.

    float totalTimeUs =
        duration * 1000000.0f;

    if (!isfinite(totalTimeUs) ||
        totalTimeUs >= 2147483647.0f)
        return false;

    // ========================================================
    // 6. Calculate each motor's individual motion profile
    // ========================================================

    for (size_t i = 0; i < count; i++) {

        Motor *m = targets[i].motor;

        if (m->moveStepsRequired == 0)
            continue;

        float distance =
            m->moveDistance;

        float acceleration =
            m->acceleration;

        // Solve:
        //
        // distance = acceleration * accelerationTime *
        //            (duration - accelerationTime)
        //
        // Use the numerically stable form of the smaller root.

        float discriminant =
            duration * duration -
            4.0f * distance / acceleration;

        if (discriminant < 0.0f) {

            // Allow for minor floating-point rounding errors.
            if (discriminant > -0.0001f)
                discriminant = 0.0f;
            else
                return false;
        }

        m->moveAccelerationTime =
            (2.0f * distance / acceleration) /
            (duration + sqrtf(discriminant));

        // Each motor uses its own configured acceleration.
        m->movePeakSpeed =
            acceleration * m->moveAccelerationTime;

        m->moveCruiseTime =
            duration - 2.0f * m->moveAccelerationTime;

        m->moveAccelerationDistance =
            0.5f * acceleration *
            m->moveAccelerationTime *
            m->moveAccelerationTime;

        // Validate the resulting profile.
        if (!isfinite(m->moveAccelerationTime) ||
            !isfinite(m->movePeakSpeed) ||
            !isfinite(m->moveCruiseTime) ||
            !isfinite(m->moveAccelerationDistance) ||
            m->moveCruiseTime < -0.0001f)
            return false;

        // Clamp tiny negative cruise times caused by rounding.
        if (m->moveCruiseTime < 0.0f)
            m->moveCruiseTime = 0.0f;

        // Verify the configured maximum speed.
        float pulseSpeedLimit =
            (1000000.0f / MIN_STEP_INTERVAL_US) /
            m->stepsPerUnit;

        float effectiveSpeedLimit =
            min(m->maxSpeed, pulseSpeedLimit);

        if (m->movePeakSpeed >
            effectiveSpeedLimit * 1.001f)
            return false;
    }

    // ========================================================
    // 7. Verify the motion profiles before moving
    // ========================================================

    // Check the calculated timing of the first and final STEP
    // events for each moving motor. This catches invalid timing
    // at the profile boundaries before any motor starts moving.

    for (size_t i = 0; i < count; i++) {

        Motor *m = targets[i].motor;

        if (m->moveStepsRequired == 0)
            continue;

        // Check both ends of the movement.
        for (uint8_t endpoint = 0; endpoint < 2; endpoint++) {

            uint32_t step =
                endpoint == 0 ? 1 : m->moveStepsRequired;

            float position =
                step / m->stepsPerUnit;

            float elapsedTime;

            if (position <= m->moveAccelerationDistance) {

                // ACCELERATION

                elapsedTime =
                    sqrtf(
                        2.0f * position / m->acceleration);

            } else if (
                position <=
                m->moveDistance - m->moveAccelerationDistance) {

                // CONSTANT SPEED

                elapsedTime =
                    m->moveAccelerationTime +
                    (position - m->moveAccelerationDistance) /
                        m->movePeakSpeed;

            } else {

                // DECELERATION

                float remainingDistance =
                    m->moveDistance - position;

                elapsedTime =
                    duration -
                    sqrtf(
                        2.0f * remainingDistance /
                        m->acceleration);
            }

            if (!isfinite(elapsedTime) ||
                elapsedTime < 0.0f ||
                elapsedTime > duration + 0.001f)
                return false;

            // Verify that the event time can be represented
            // safely as a microsecond offset.
            float eventOffsetUs =
                ceilf(elapsedTime * 1000000.0f);

            if (!isfinite(eventOffsetUs) ||
                eventOffsetUs < 0.0f ||
                eventOffsetUs >= 2147483647.0f)
                return false;
        }
    }

    // ========================================================
    // 8. Prepare the motors
    // ========================================================

    for (size_t i = 0; i < count; i++) {

        Motor *m = targets[i].motor;

        if (m->moveStepsRequired == 0)
            continue;

        // Set movement direction.
        bool positive =
            m->moveDirection > 0.0f;

        digitalWrite(
            m->dirPin,
            positive != m->invertDirection ? HIGH : LOW);

        m->moving = true;
    }

    // Allow DIR signals to settle before the first STEP pulse.
    delayMicroseconds(5);

    uint32_t startTime = micros();

    // ========================================================
    // 9. Generate independently timed STEP pulses
    // ========================================================

    uint32_t remainingEvents = 0;

    for (size_t i = 0; i < count; i++) {
        remainingEvents += targets[i].motor->moveStepsRequired;
    }

    while (remainingEvents > 0) {

        uint32_t earliestEvent = UINT32_MAX;

        // ----------------------------------------------------
        // Calculate the next STEP event for every motor
        // ----------------------------------------------------

        for (size_t i = 0; i < count; i++) {

            Motor *m = targets[i].motor;

            if (m->moveNextStep > m->moveStepsRequired) {

                m->moveNextEventTime_us = UINT32_MAX;
                continue;
            }

            // Distance traveled when this motor reaches its
            // next whole step position.

            float position =
                m->moveNextStep / m->stepsPerUnit;

            float elapsedTime;

            if (position <= m->moveAccelerationDistance) {

                // ACCELERATION
                //
                // Position = 0.5 * acceleration * time^2

                elapsedTime =
                    sqrtf(
                        2.0f * position / m->acceleration);

            } else if (
                position <=
                m->moveDistance - m->moveAccelerationDistance) {

                // CONSTANT SPEED

                elapsedTime =
                    m->moveAccelerationTime +
                    (position - m->moveAccelerationDistance) /
                        m->movePeakSpeed;

            } else {

                // DECELERATION
                //
                // Calculate backwards from the final position.

                float remainingDistance =
                    m->moveDistance - position;

                elapsedTime =
                    duration -
                    sqrtf(
                        2.0f * remainingDistance /
                        m->acceleration);
            }

            // Round up to the next microsecond.
            m->moveNextEventTime_us =
                (uint32_t)ceilf(elapsedTime * 1000000.0f);

            if (m->moveNextEventTime_us < earliestEvent)
                earliestEvent = m->moveNextEventTime_us;
        }

        if (earliestEvent == UINT32_MAX)
            break;

        // ----------------------------------------------------
        // Wait for the earliest STEP event
        // ----------------------------------------------------

        uint32_t eventTime =
            startTime + earliestEvent;

        while ((int32_t)(micros() - eventTime) < 0) {
        }

        // If execution is late, shift the remaining schedule
        // forward to prevent bursts of catch-up steps.

        int32_t lateness =
            (int32_t)(micros() - eventTime);

        if (lateness > 0)
            startTime += (uint32_t)lateness;

        // ----------------------------------------------------
        // Pulse every motor whose next event is due now
        // ----------------------------------------------------

        for (size_t i = 0; i < count; i++) {

            Motor *m = targets[i].motor;

            if (m->moveNextEventTime_us == earliestEvent) {
                digitalWrite(m->stepPin, HIGH);
            }
        }

        delayMicroseconds(STEP_PULSE_WIDTH_US);

        // ----------------------------------------------------
        // Return STEP pins to LOW and advance step counters
        // ----------------------------------------------------

        for (size_t i = 0; i < count; i++) {

            Motor *m = targets[i].motor;

            if (m->moveNextEventTime_us == earliestEvent) {

                digitalWrite(m->stepPin, LOW);

                m->moveNextStep++;
                remainingEvents--;
            }
        }
    }

    // Allow STEP signals to settle before another direction change.
    delayMicroseconds(5);

    // ========================================================
    // 10. Update motor positions and states
    // ========================================================

    for (size_t i = 0; i < count; i++) {

        Motor *m = targets[i].motor;

        m->currentPositionSteps =
            m->targetPositionSteps;

        m->moving = false;
    }

    return true;
}

// Establish initial assumed motor positions without physically homing.
void readyMotors() {
    for (uint8_t i = 0; i < MOTOR_COUNT; i++) {
        Motor &motor = motors[i];

        motor.currentPositionSteps = 0;
        motor.targetPositionSteps = 0;
        motor.positionKnown = true;
    }
}

void setup() {
    Serial.begin(115200);

    initMotors();

    readyMotors();
}

void loop() {
    move({{&motors[0], 90.0}}, 10, false);
    move({{&motors[0], 180.0}, {&motors[1], 45.0}}, 20, false);
    move({{&motors[0], 90.0}}, 40, true);
    move({{&motors[0], -90.0}, {&motors[1], 45.0}}, 30, true);
    move({{&motors[0], 0.0}, {&motors[1], 0.0}}, 60, false);
}
