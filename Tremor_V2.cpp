// === LIBRARIES ===

// Includes the Freq limiter and smoother output

#include <Wire.h>
#include <Adafruit_Sensor.h>
#include <Adafruit_MMA8451.h>

// === HARDWARE PINS ===
#define LED_PIN 9         // PWM Pin for LED alert system

// === SIGNAL PROCESSING CONSTANTS ===
const float TARGET_FREQUENCY = 50.0; // The expected sampling rate in Hz (50 samples per second)
const int PEAK_WINDOW_MS = 100;

// === TREMOR THRESHOLD ===
const float PEAK_THRESHOLD = 0.5; // Trigger alert if peak amplitude exceeds 0.5 m/s^2

// === FILTER COEFFICIENTS (2 Hz to 6 Hz Band-Pass) ===
// High-Pass Filter @ ~2 Hz
const float HPF_B0 = 0.94056;
const float HPF_B1 = -1.88112;
const float HPF_B2 = 0.94056;
const float HPF_A1 = -1.87979;
const float HPF_A2 = 0.88245;

// Low-Pass Filter @ ~6 Hz
const float LPF_B0 = 0.03562;
const float LPF_B1 = 0.07124;
const float LPF_B2 = 0.03562;
const float LPF_A1 = -1.63660;
const float LPF_A2 = 0.77908;

// === GLOBAL FILTER STATE VARIABLES ===
float x_hpf[3] = {0.0, 0.0, 0.0}; 
float y_hpf[3] = {0.0, 0.0, 0.0}; 
float x_lpf[3] = {0.0, 0.0, 0.0}; 
float y_lpf[3] = {0.0, 0.0, 0.0}; 

// === PEAK DETECTION VARIABLES ===
float peakAmplitude = 0.0;
unsigned long lastPeakTime = 0;
bool alertActive = false;
unsigned long lastAlertToggle = 0;
const int ALERT_TOGGLE_MS = 100;

// === SENSOR OBJECT ===
Adafruit_MMA8451 mma = Adafruit_MMA8451();

// ===================================
// === FUNCTION DEFINITIONS START ===
// ===================================

void setupSensor() {
  Serial.begin(115200);
  Serial.println("Tremor Detector Initializing...");

  if (!mma.begin(0x1D)) {
    Serial.println("FATAL ERROR: Could not find MMA8451 sensor! Check wiring.");
    while (1) delay(10);
  }
  
  Serial.println("MMA8451 Sensor Found (Address 0x1D).");
  mma.setRange(MMA8451_RANGE_8_G);
  mma.setDataRate(MMA8451_DATARATE_50_HZ); 
  Serial.print("Range: ");
  Serial.print(mma.getRange());
  Serial.println("G. Data Rate: 50 Hz.");
}

float readAccelerationMagnitude() {
  mma.read();
  sensors_event_t event;
  mma.getEvent(&event);

  float acc_x = event.acceleration.x;
  float acc_y = event.acceleration.y;
  float acc_z = event.acceleration.z;

  float magnitude = sqrt(acc_x * acc_x + acc_y * acc_y + acc_z * acc_z);
  float dynamicSignal = fabs(magnitude - 9.80665); // Subtract gravity (1G)

  return dynamicSignal;
}

float applyBandPassFilter(float inputSignal) {
  // --- STAGE 1: HIGH-PASS FILTER ---
  float output_hpf = HPF_B0 * inputSignal + HPF_B1 * x_hpf[1] + HPF_B2 * x_hpf[2] -
                     HPF_A1 * y_hpf[1] - HPF_A2 * y_hpf[2];

  x_hpf[2] = x_hpf[1]; x_hpf[1] = inputSignal;
  y_hpf[2] = y_hpf[1]; y_hpf[1] = output_hpf;

  // --- STAGE 2: LOW-PASS FILTER ---
  float output_lpf = LPF_B0 * output_hpf + LPF_B1 * x_lpf[1] + LPF_B2 * x_lpf[2] -
                     LPF_A1 * y_lpf[1] - LPF_A2 * y_lpf[2];

  x_lpf[2] = x_lpf[1]; x_lpf[1] = output_hpf;
  y_lpf[2] = y_lpf[1]; y_lpf[1] = output_lpf;

  return output_lpf;
}

void updatePeakAmplitude(float filteredSignal) {
  unsigned long currentTime = millis();
  float absSignal = fabs(filteredSignal); 

  if (absSignal > peakAmplitude) {
    peakAmplitude = absSignal;
  }

  if (currentTime - lastPeakTime >= PEAK_WINDOW_MS) {
    if (peakAmplitude > PEAK_THRESHOLD) {
      alertActive = true;
    } else {
      alertActive = false;
    }
    
    peakAmplitude = 0.0;
    lastPeakTime = currentTime;
  }
}

void handleAlert() {
  unsigned long currentTime = millis();

  if (alertActive) {
    if (currentTime - lastAlertToggle >= ALERT_TOGGLE_MS) {
      digitalWrite(LED_PIN, !digitalRead(LED_PIN)); // Toggle LED state
      lastAlertToggle = currentTime;
    }
  } else {
    digitalWrite(LED_PIN, LOW);
  }
}

// ===================================
// === ARDUINO SETUP AND LOOP ===
// ===================================

void setup() {
  setupSensor();
  pinMode(LED_PIN, OUTPUT);
}

void loop() {
  unsigned long startTime = micros();

  // 1-4. Sensor Read, Filter, Peak Detection, and Alert Handling
  float rawSignal = readAccelerationMagnitude();
  float filteredSignal = applyBandPassFilter(rawSignal);
  updatePeakAmplitude(filteredSignal);
  handleAlert();

  // 5. DEBUGGING & VISUALIZATION (For Serial Plotter)
  Serial.print(filteredSignal * 100.0);
  Serial.print(",");
  Serial.print(peakAmplitude * 100.0);
  Serial.print(",");
  Serial.print(PEAK_THRESHOLD * 100.0);
  Serial.print(",");
  Serial.println(alertActive ? 400 : 200);

  // 6. MAINTAIN FIXED SAMPLING RATE (50 Hz) - Optimized with Integer Math
  const unsigned long TARGET_MICROSECONDS = 20000; // 1,000,000 / 50 Hz = 20,000 µs
  unsigned long endTime = micros();
  unsigned long timeTaken = endTime - startTime;
  
  if (timeTaken < TARGET_MICROSECONDS) {
    delayMicroseconds(TARGET_MICROSECONDS - timeTaken);
  }
}