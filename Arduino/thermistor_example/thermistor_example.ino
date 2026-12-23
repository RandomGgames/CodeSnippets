
/*
  Arduino Nano - 100K NTC Thermistor Temperature Reader Example Script

  What this script does:
    This sketch reads thermistor resistance and calculates temperature
    using either a two-point Beta calibration or a three-point
    Steinhart-Hart calibration.

  Hardware:
  - Arduino Nano (ATmega328P)
  - 100K NTC thermistor
  - 100K fixed resistor

  Wiring:
    Connect the 100K NTC thermistor in series with the 100K resistor.
    Connect the open end of the fixed resistor to 5V.
    Connect the midpoint between the fixed resistor and thermistor to A0.
    Connect the open lead of the thermistor to GND.

  Calibration:
    Measure the thermistor resistance at known temperatures.
    Update the calibration values below.

  The default values are approximate for a typical 100K NTC
  thermistor with a Beta value of approximately 3950 K.
*/

// ============================================================
// Configuration
// ============================================================

// Analog input connected to the voltage divider.
const uint8_t THERMISTOR_PIN = A0;

// Actual measured resistance of the fixed series resistor.
const float FIXED_RESISTOR_OHMS = 100000.0;

// Set true if the thermistor is connected between A0 and GND.
// Set false if the thermistor is connected between 5V and A0.
// This determines which voltage-divider equation is used.
const bool THERMISTOR_ON_GND_SIDE = true;

// Thermistor calibration for the Beta and Steinhart-Hart equations.
// Only 1 and 2 are needed for Beta. Include 3 for Steinhart-Hart.
const float CALIBRATION_TEMP_1 = -5.0; // (Celsius)
const float CALIBRATION_TEMP_2 = 25.0; // (Celsius)
const float CALIBRATION_TEMP_3 = 85.0; // (Celsius)

const float CALIBRATION_RESISTANCE_1 = 461699.0; // (ohms)
const float CALIBRATION_RESISTANCE_2 = 100000.0; // (ohms)
const float CALIBRATION_RESISTANCE_3 = 9121.0;   // (ohms)

// Averaging configuration.
const uint8_t SAMPLE_COUNT = 10;   // Number of ADC readings averaged per measurement.
const uint8_t SAMPLE_DELAY_MS = 5; // Delay between individual ADC readings, in milliseconds.

// Temperature smoothing configuration.
const float SMOOTHING_FACTOR = 0.2; // Higher values respond faster; lower values produce smoother readings. A factor of 0.2 means the reported temperature moves 20% of the way toward the latest measurement each update.

// Main loop measurement interval.
const unsigned long MEASUREMENT_INTERVAL_MS = 1000;

// ============================================================
// Variables
// ============================================================

// Stores the most recent measurement time.
unsigned long lastMeasurementTime = 0;

// Stores the calculated Beta coefficient.
float thermistorBeta = 0.0;

// Stores the calculated Steinhart-Hart coefficients.
float SH_A = 0.0;
float SH_B = 0.0;
float SH_C = 0.0;

// Stores the smoothed temperature between measurements.
float smoothedTemperatureK = 0.0;

// Tracks whether the smoothing variable has been initialized.
bool temperatureInitialized = false;

// ============================================================
// SETUP
// ============================================================

void setup() {
    // Initialize serial communication for reporting calibration results and temperature readings.
    Serial.begin(115200);

    // Configure the thermistor input pin and use the Arduino's default analog voltage reference.
    pinMode(THERMISTOR_PIN, INPUT);
    analogReference(DEFAULT); // Use the Arduino's supply voltage (typically 5V) as the ADC reference voltage.

    // Calculate the thermistor coefficients before taking any temperature measurements.
    calculateBeta();
    calculateSteinhartHartCoefficients();
}

// ============================================================
// MAIN LOOP
// ============================================================

void loop() {
    // Check whether enough time has passed since the previous measurement.
    if (millis() - lastMeasurementTime >= MEASUREMENT_INTERVAL_MS) {
        lastMeasurementTime = millis();

        // Measure the thermistor resistance using averaged ADC readings.
        float resistance = getThermistorResistance();

        // Calculate temperature in Kelvin using the selected calibration method.
        float temperatureK = getTemperatureUsingBeta(resistance);
        // float temperatureK = getTemperatureUsingSteinhartHart(resistance);

        // Smooth the temperature using the previous reported temperature.
        temperatureK = smoothTemperature(temperatureK);

        // Convert the calculated temperature into Celsius and Fahrenheit.
        float temperatureC = kelvinToCelsius(temperatureK);
        float temperatureF = kelvinToFahrenheit(temperatureK);

        // Print the calculated temperatures.
        Serial.print("TemperatureC:");
        Serial.println(temperatureC, 2);
        Serial.print("TemperatureF:");
        Serial.println(temperatureF, 2);
    }
}

// ============================================================
// FUNCTIONS
// ============================================================

float getThermistorResistance() {
    // Accumulate multiple ADC readings to reduce measurement noise.
    unsigned long adcTotal = 0;

    for (uint8_t i = 0; i < SAMPLE_COUNT; i++) {
        adcTotal += analogRead(THERMISTOR_PIN);
        delay(SAMPLE_DELAY_MS);
    }

    // Calculate the average ADC reading.
    float adcAverage = (float)adcTotal / SAMPLE_COUNT;

    // Prevent division by zero when the ADC reading is at either endpoint.
    if (adcAverage <= 0.0 || adcAverage >= 1023.0)
        return NAN;

    // Calculate thermistor resistance using the appropriate voltage-divider equation.
    if (THERMISTOR_ON_GND_SIDE) {
        // Thermistor connected between A0 and GND.
        return FIXED_RESISTOR_OHMS * (adcAverage / (1023.0 - adcAverage));
    } else {
        // Thermistor connected between 5V and A0.
        return FIXED_RESISTOR_OHMS * ((1023.0 - adcAverage) / adcAverage);
    }
}

void calculateBeta() {
    // Convert both calibration temperatures from Celsius to Kelvin.
    float temp1K = celsiusToKelvin(CALIBRATION_TEMP_1);
    float temp2K = celsiusToKelvin(CALIBRATION_TEMP_2);

    // Calculate the Beta coefficient using the two known resistance and temperature pairs.
    // Beta = ln(R1 / R2) / ((1 / T1) - (1 / T2))
    thermistorBeta = log(CALIBRATION_RESISTANCE_1 / CALIBRATION_RESISTANCE_2) / ((1.0 / temp1K) - (1.0 / temp2K));
}

void calculateSteinhartHartCoefficients() {
    // Convert all three calibration temperatures from Celsius to Kelvin.
    float temp1K = celsiusToKelvin(CALIBRATION_TEMP_1);
    float temp2K = celsiusToKelvin(CALIBRATION_TEMP_2);
    float temp3K = celsiusToKelvin(CALIBRATION_TEMP_3);

    // Calculate the natural logarithm of each calibration resistance.
    // These values are used in the Steinhart-Hart equation.
    float x1 = log(CALIBRATION_RESISTANCE_1);
    float x2 = log(CALIBRATION_RESISTANCE_2);
    float x3 = log(CALIBRATION_RESISTANCE_3);

    // Build an augmented matrix representing the three Steinhart-Hart equations.
    // Each row represents: A + B*ln(R) + C*ln(R)^3 = 1/T
    float matrix[3][4] = {
        {1.0, x1, x1 * x1 * x1, 1.0 / temp1K},
        {1.0, x2, x2 * x2 * x2, 1.0 / temp2K},
        {1.0, x3, x3 * x3 * x3, 1.0 / temp3K}};

    // Solve the matrix to obtain the three Steinhart-Hart coefficients.
    // Perform Gaussian elimination to solve the three simultaneous equations.
    // Each iteration selects a pivot row and eliminates the corresponding column
    // from the other rows.
    for (int i = 0; i < 3; i++) {

        // Divide the current row by its pivot value.
        // This normalizes the pivot to 1.
        float divisor = matrix[i][i];

        for (int j = i; j < 4; j++) {
            matrix[i][j] /= divisor;
        }

        // Eliminate the pivot column from every other row.
        for (int k = 0; k < 3; k++) {
            if (k == i)
                continue;

            // Determine how much of the pivot row must be subtracted.
            float factor = matrix[k][i];

            for (int j = i; j < 4; j++) {
                matrix[k][j] -= factor * matrix[i][j];
            }
        }
    }

    // Store the solved coefficients for use in temperature calculations.
    SH_A = matrix[0][3];
    SH_B = matrix[1][3];
    SH_C = matrix[2][3];
}

float getTemperatureUsingBeta(float resistance) {
    // Check that the measured resistance and calibrated Beta coefficient are valid.
    if (isnan(resistance) || resistance <= 0.0 || thermistorBeta == 0.0)
        return NAN;

    // Convert the first calibration temperature from Celsius to Kelvin.
    float temp1K = celsiusToKelvin(CALIBRATION_TEMP_1);

    // Calculate temperature in Kelvin using the Beta equation.
    // T = 1 / (1/T1 + ln(R/R1) / Beta)
    return 1.0 / ((1.0 / temp1K) + (log(resistance / CALIBRATION_RESISTANCE_1) / thermistorBeta));
}

float getTemperatureUsingSteinhartHart(float resistance) {
    // Check that the measured resistance is valid.
    if (isnan(resistance) || resistance <= 0.0)
        return NAN;

    // Calculate the natural logarithm of the measured thermistor resistance.
    float logResistance = log(resistance);

    // Calculate the denominator of the Steinhart-Hart equation.
    // Denominator = A + B*ln(R) + C*ln(R)^3
    float denominator = SH_A + (SH_B * logResistance) + (SH_C * logResistance * logResistance * logResistance);

    // Prevent division by zero or invalid temperature results.
    if (denominator <= 0.0)
        return NAN;

    // Calculate temperature in Kelvin.
    return 1.0 / denominator;
}

float smoothTemperature(float temperatureK) {
    // Initialize the smoothed temperature using the first valid measurement.
    // This prevents the reported temperature from starting at zero.
    if (!temperatureInitialized) {
        smoothedTemperatureK = temperatureK;
        temperatureInitialized = true;

        return smoothedTemperatureK;
    }

    // Calculate the difference between the new measurement and the current smoothed temperature.
    float temperatureDifference = temperatureK - smoothedTemperatureK;

    // Adjust the reported temperature proportionally to the difference.
    // Larger differences produce larger adjustments.
    smoothedTemperatureK += temperatureDifference * SMOOTHING_FACTOR;

    return smoothedTemperatureK;
}

float kelvinToCelsius(float kelvin) {
    // C = K - 273.15
    return kelvin - 273.15;
}

float kelvinToFahrenheit(float kelvin) {
    // F = (K - 273.15) * 9/5 + 32
    return (kelvin - 273.15) * 1.8 + 32.0;
}

float celsiusToKelvin(float celsius) {
    // K = C + 273.15
    return celsius + 273.15;
}

float celsiusToFahrenheit(float celsius) {
    // F = (C * 9/5) + 32
    return (celsius * 1.8) + 32.0;
}

float fahrenheitToKelvin(float fahrenheit) {
    // K = (F - 32) * 5/9 + 273.15
    return ((fahrenheit - 32.0) / 1.8) + 273.15;
}

float fahrenheitToCelsius(float fahrenheit) {
    // C = (F - 32) * 5/9
    return (fahrenheit - 32.0) / 1.8;
}
