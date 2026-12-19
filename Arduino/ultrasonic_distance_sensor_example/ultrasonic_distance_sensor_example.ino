#include <Arduino.h>

/*
  Board:
    Arduino Nano (ATmega328P)
  Sensor:
    HC-SR04 Ultrasonic Distance Sensor
  WIRING:
    HC-SR04    Arduino Nano
      VCC   -->  5V
      GND   -->  GND
      TRIG  -->  D9
      ECHO  -->  D10
  PIN EXPLANATION:
    D9 - TRIG (Trigger Output) - Arduino sends a short 10us HIGH pulse to initiate a measurement.
    D10 - ECHO (Echo Input) - Sensor outputs a HIGH pulse whose duration represents the ultrasonic round-trip travel time.
    5V - Power supply for the sensor.
    GND - Common electrical ground.
  WHY THESE PINS?
    D9 and D10 are ordinary digital I/O pins. They are selected for convenience and can be changed to other suitable digital pins by updating ULTRASONIC_SENSOR1_TRIG_PIN and ULTRASONIC_SENSOR1_ECHO_PIN. No dedicated hardware timer or interrupt pin is required. pulseIn() measures the ECHO pulse duration in this example.
  NOTES:
    Typical operating voltage: 5V.
    Approximate measurement range: 2-400 cm.
    Avoid soft or angled surfaces when testing.
  MEASUREMENT TIMING:
    MEASUREMENT_INTERVAL = 100 ms
      Minimum time between measurement starts. 100 ms provides approximately 10 readings per second. Also gives the HC-SR04 enough time between pings to reduce interference from echoes left over from the previous measurement.
    ECHO_TIMEOUT = 30000 us (30 ms)
      Maximum time pulseIn() waits for an echo pulse. If no echo is received within this time, pulseIn() returns 0 and the measurement is treated as invalid. 30 ms is longer than needed for the HC-SR04's normal operating range, but prevents the program from waiting indefinitely.
    TIMING NOTE:
      The measurement interval is measured from the start of one measurement to the start of the next. If pulseIn() takes 30 ms to time out, the next measurement will still start approximately 100 ms after the previous one began.
*/

// ==========================================
// Configuration
// ==========================================

// ULTRASONIC SENSOR PINS
constexpr uint8_t ULTRASONIC_SENSOR1_TRIG_PIN = 9;
constexpr uint8_t ULTRASONIC_SENSOR1_ECHO_PIN = 10;

// ULTRASONIC SENSOR MEASUREMENT SETTINGS

constexpr unsigned long ULTRASONIC_SENSOR1_MEASUREMENT_INTERVAL_MS = 100; // Minimum time between measurements (ms).
constexpr unsigned long ULTRASONIC_SENSOR1_ECHO_TIMEOUT_US = 30000UL;     // Maximum time to wait for an echo (us).

// ==========================================
// Init Variables
// ==========================================

unsigned long ultrasonicSensor1LastMeasurementMs = 0; // Timestamp (ms) when the last measurement started.
float ultrasonicSensor1DistanceCm = 0;                // Most recently calculated distance (cm).
bool ultrasonicSensor1ValidReading = false;           // Indicates whether the most recent measurement was valid.

// ==========================================
// Setup
// ==========================================

void setup() {
    Serial.begin(115200);

    // Initialize sensor pins.
    pinMode(ULTRASONIC_SENSOR1_TRIG_PIN, OUTPUT);
    pinMode(ULTRASONIC_SENSOR1_ECHO_PIN, INPUT);
    digitalWrite(ULTRASONIC_SENSOR1_TRIG_PIN, LOW);
}

// ==========================================
// Main Loop
// ==========================================

void loop() {
    // Check whether enough time has elapsed since the previous measurement.
    // Using millis() avoids blocking the main loop with delay().
    unsigned long currentMillis = millis();

    if (currentMillis - ultrasonicSensor1LastMeasurementMs >= ULTRASONIC_SENSOR1_MEASUREMENT_INTERVAL_MS) {
        ultrasonicSensor1LastMeasurementMs = currentMillis;

        // Perform measurement and update reading validity.
        ultrasonicSensor1DistanceCm = measureUltrasonicSensor1Distance();
        ultrasonicSensor1ValidReading = (ultrasonicSensor1DistanceCm > 0);

        // Output measurement results.
        printUltrasonicSensor1Distance();
    }
}

// ==========================================
// Ultrasonic Measurement
// ==========================================

/*
  FUNCTION: measureUltrasonicSensor1Distance()

  PURPOSE:
    Measures the distance to an object using the HC-SR04 ultrasonic sensor.

  OPERATION:
    1. Sends a 10us trigger pulse to initiate a measurement.
    2. Measures the duration of the returned ECHO pulse.
    3. Converts the round-trip travel time into one-way distance.

  RETURNS:
    Distance in centimeters (cm).
    Returns -1 if no valid echo is received before ULTRASONIC_SENSOR1_ECHO_TIMEOUT_US expires.
*/

float measureUltrasonicSensor1Distance() {
    // Send trigger pulse.
    digitalWrite(ULTRASONIC_SENSOR1_TRIG_PIN, LOW);
    delayMicroseconds(2);
    digitalWrite(ULTRASONIC_SENSOR1_TRIG_PIN, HIGH);
    delayMicroseconds(10);
    digitalWrite(ULTRASONIC_SENSOR1_TRIG_PIN, LOW);

    // Measure echo pulse duration.
    unsigned long ultrasonicSensor1EchoDurationUs = pulseIn(ULTRASONIC_SENSOR1_ECHO_PIN, HIGH, ULTRASONIC_SENSOR1_ECHO_TIMEOUT_US);

    // Check whether pulseIn() timed out.
    // A duration of 0 indicates that no valid ECHO pulse was received
    // within ULTRASONIC_SENSOR1_ECHO_TIMEOUT_US. Return -1 to indicate an invalid measurement.
    if (ultrasonicSensor1EchoDurationUs == 0) {
        return -1;
    }

    // Convert echo pulse duration into distance.
    //
    // The measured duration represents the total round-trip travel time
    // of the ultrasonic wave (sensor -> object -> sensor).
    //
    // Speed of sound at approximately 20°C: 0.0343 cm/us.
    //
    // Divide by 2 to calculate the one-way distance to the object.
    float ultrasonicSensor1CalculatedDistanceCm = ultrasonicSensor1EchoDurationUs * 0.0343 / 2.0;

    return ultrasonicSensor1CalculatedDistanceCm;
}

// ==========================================
// Serial Output
// ==========================================

/*
  FUNCTION: printUltrasonicSensor1Distance()

  PURPOSE:
    Outputs the most recent distance measurement to the Serial Monitor.

  OPERATION:
    1. Checks whether the most recent measurement was valid.
    2. Prints the distance in centimeters with one decimal place.
    3. Prints 0 if the measurement was invalid.

  OUTPUT FORMAT:
    Distance:XX.X
    Distance:0
*/

void printUltrasonicSensor1Distance() {
    Serial.print("UltrasonicSensor1_DistanceCm:");

    if (ultrasonicSensor1ValidReading) {
        Serial.println(ultrasonicSensor1DistanceCm, 1);
    } else {
        Serial.println(0);
    }
}