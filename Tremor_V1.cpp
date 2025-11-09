// === LIBRARIES ===
// Required libraries for the MMA8451 Accelerometer
#include <Wire.h>
#include <Adafruit_Sensor.h>
#include <Adafruit_MMA8451.h>

// === HARDWARE PINS ===
#define LED_PIN 9         // PWM Pin for LED alert system (Connect an LED and a resistor here)

// === SIGNAL PROCESSING CONSTANTS ===
// The target frequency range for Parkinsonian tremor is 2 Hz to 6 Hz.
const float TARGET_FREQUENCY = 50.0; // The expected sampling rate in Hz (50 samples per second)

// This window size (in milliseconds) determines how quickly the peak amplitude value updates.
const int PEAK_WINDOW_MS = 100;

// === TREMOR THRESHOLD ===
// This value determines the sensitivity. It will likely need calibration.
const float PEAK_THRESHOLD = 0.5; // Trigger alert if peak amplitude exceeds 0.5 m/s^2

// === FILTER COEFFICIENTS (Derived for TARGET_FREQUENCY = 50 Hz) ===
// These coefficients implement a Band-Pass Filter (2 Hz to 6 Hz).

// Biquad 1: High-Pass Filter @ ~2 Hz
const float HPF_B0 = 0.94056;
const float HPF_B1 = -1.88112;
const float HPF_B2 = 0.94056;
const float HPF_A1 = -1.87979;
const float HPF_A2 = 0.88245;

// Biquad 2: Low-Pass Filter @ ~6 Hz
const float LPF_B0 = 0.03562;
const float LPF_B1 = 0.07124;
const float LPF_B2 = 0.03562;
const float LPF_A1 = -1.63660;
const float LPF_A2 = 0.77908;

// === GLOBAL FILTER STATE VARIABLES ===
// State variables for the High-Pass Filter
float x_hpf[3] = {0.0, 0.0, 0.0}; 
float y_hpf[3] = {0.0, 0.0, 0.0}; 

// State variables for the Low-Pass Filter
float x_lpf[3] = {0.0, 0.0, 0.0}; 
float y_lpf[3] = {0.0, 0.0, 0.0}; 

// === PEAK DETECTION VARIABLES ===
float peakAmplitude = 0.0;
unsigned long lastPeakTime = 0;
bool alertActive = false;
unsigned long lastAlertToggle = 0;
const int ALERT_TOGGLE_MS = 100; // 5 Hz blink rate

// === SENSOR OBJECT ===
Adafruit_MMA8451 mma = Adafruit_MMA8451();

// ===================================
// === FUNCTION DEFINITIONS START ===
// ===================================

/**
 * @brief Initializes the MMA8451 sensor and verifies communication at the known address (0x1D).
 */
void setupSensor() {
  Serial.begin(115200);
  Serial.println("Tremor Detector Initializing...");

  // Use the address 0x1D confirmed by the I2C scanner.
  if (!mma.begin(0x1D)) {
    Serial.println("FATAL ERROR: Could not find MMA8451 sensor at address 0x1D! Check wiring.");
    while (1) delay(10); // Halt program
  }
  
  Serial.println("MMA8451 Sensor Found (Address 0x1D).");

  // Configure the sensor 
  mma.setRange(MMA8451_RANGE_8_G);  // Set range to +/- 8G
  // Corrected data rate constant for your library version:
  mma.setDataRate(MMA8451_DATARATE_50_HZ); // Match data rate to software filter frequency
  
  Serial.print("Range: ");
  Serial.print(mma.getRange());
  Serial.println("G. Data Rate: 50 Hz.");
}

/**
 * @brief Reads the current acceleration data from the MMA8451 and computes the magnitude.
 * @return The magnitude of the acceleration vector in m/s^2.
 */
float readAccelerationMagnitude() {
  // Read sensor data
  mma.read();
  sensors_event_t event;
  mma.getEvent(&event);

  float acc_x = event.acceleration.x;
  float acc_y = event.acceleration.y;
  float acc_z = event.acceleration.z;

  // Calculate the vector magnitude (Total Acceleration)
  float magnitude = sqrt(acc_x * acc_x + acc_y * acc_y + acc_z * acc_z);

  // Subtract 1G (gravity) to get the dynamic signal (shaking motion).
  float dynamicSignal = fabs(magnitude - 9.80665);

  return dynamicSignal;
}

/**
 * @brief Applies the IIR Band-Pass Filter (HPF -> LPF) to the input signal.
 * @param inputSignal The dynamic acceleration magnitude.
 * @return The tremor signal, filtered to 2-6 Hz.
 */
float applyBandPassFilter(float inputSignal) {
  // --- STAGE 1: HIGH-PASS FILTER (HPF) ---
  float output_hpf = HPF_B0 * inputSignal + HPF_B1 * x_hpf[1] + HPF_B2 * x_hpf[2] -
                     HPF_A1 * y_hpf[1] - HPF_A2 * y_hpf[2];

  // Shift the HPF state variables
  x_hpf[2] = x_hpf[1];
  x_hpf[1] = inputSignal;
  y_hpf[2] = y_hpf[1];
  y_hpf[1] = output_hpf;

  // --- STAGE 2: LOW-PASS FILTER (LPF) ---
  float output_lpf = LPF_B0 * output_hpf + LPF_B1 * x_lpf[1] + LPF_B2 * x_lpf[2] -
                     LPF_A1 * y_lpf[1] - LPF_A2 * y_lpf[2];

  // Shift the LPF state variables
  x_lpf[2] = x_lpf[1];
  x_lpf[1] = output_hpf;
  y_lpf[2] = y_lpf[1];
  y_lpf[1] = output_lpf;

  return output_lpf;
}

/**
 * @brief Updates the peak amplitude measurement within the defined window and sets the alert flag.
 */
void updatePeakAmplitude(float filteredSignal) {
  unsigned long currentTime = millis();
  float absSignal = fabs(filteredSignal); 

  // Track the largest peak observed in the current window
  if (absSignal > peakAmplitude) {
    peakAmplitude = absSignal;
  }

  // If the peak window time has expired (100ms), evaluate the observed peak
  if (currentTime - lastPeakTime >= PEAK_WINDOW_MS) {
    
    // Check if the peak from the *last* window exceeded the threshold
    if (peakAmplitude > PEAK_THRESHOLD) {
      alertActive = true;
    } else {
      alertActive = false;
    }
    
    // Reset the peak amplitude for the next measurement window
    peakAmplitude = 0.0;
    lastPeakTime = currentTime;
  }
}

/**
 * @brief Handles the visual blinking of the LED based on the alert status.
 */
void handleAlert() {
  unsigned long currentTime = millis();

  if (alertActive) {
    // Blink the LED at a 5 Hz rate (100ms ON / 100ms OFF)
    if (currentTime - lastAlertToggle >= ALERT_TOGGLE_MS) {
      if (digitalRead(LED_PIN) == HIGH) {
        digitalWrite(LED_PIN, LOW);
      } else {
        digitalWrite(LED_PIN, HIGH);
      }
      lastAlertToggle = currentTime;
    }
  } else {
    // Turn the LED off when no alert is active
    digitalWrite(LED_PIN, LOW);
  }
}

// ===================================
// === ARDUINO SETUP AND LOOP ===
// ===================================

void setup() {
  // Initialize the sensor and serial communication
  setupSensor();
  pinMode(LED_PIN, OUTPUT);
}

void loop() {
  unsigned long startTime = micros();

  // 1. READ THE RAW ACCELERATION 
  float rawSignal = readAccelerationMagnitude();

  // 2. APPLY THE BAND-PASS FILTER 
  float filteredSignal = applyBandPassFilter(rawSignal);

  // 3. QUANTIFY THE TREMOR (Peak Amplitude) and set the alert
  updatePeakAmplitude(filteredSignal);

  // 4. HANDLE THE VISUAL ALERT (LED)
  handleAlert();

  // 5. DEBUGGING & VISUALIZATION (For Serial Plotter)
  // Outputs: Filtered Signal, Peak Amplitude, Threshold, Alert Status (200 or 400)
  Serial.print(filteredSignal * 100.0);
  Serial.print(",");
  Serial.print(peakAmplitude * 100.0);
  Serial.print(",");
  Serial.print(PEAK_THRESHOLD * 100.0);
  Serial.print(",");
  Serial.println(alertActive ? 400 : 200);

  // 6. MAINTAIN FIXED SAMPLING RATE (50 Hz)
  unsigned long endTime = micros();
  unsigned long requiredDelay = (1000000 / TARGET_FREQUENCY) - (endTime - startTime);
  if (requiredDelay > 0) {
    delayMicroseconds(requiredDelay);
  }
}