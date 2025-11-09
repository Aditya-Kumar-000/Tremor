import serial
import joblib
import numpy as np
import pandas as pd
import time
import csv
import statistics
import matplotlib.pyplot as plt
from datetime import date

# --- 1. Configuration ---

# --- Device Config ---
ARDUINO_PORT = 'COM3' 
BAUD_RATE = 115200

# --- File Config ---
MODEL_FILE = 'tremor_model.joblib'
LOG_FILE = 'patient_tremor_log.csv'
PLOT_FILE = 'tremor_trend.png'

# --- ML Config ---
COLUMN_NAMES = ['filtered_signal', 'peak_amplitude', 'raw_signal']
LABEL_MAP = { 0: 'IDLE', 1: 'NORMAL MOVEMENT', 2: 'TREMOR' }

# --- Analysis Config ---
# The "Idle Latency" fix: If raw signal is below this, force IDLE.
# This value (0.1 m/s^2) is a good starting point.
IDLE_FORCE_THRESHOLD = 0.1 

# The "Stable Display" fix: How often to update the screen (in seconds).
DISPLAY_UPDATE_INTERVAL = 0.2 # 5 times per second

# The "Trend" fix: How many days to use for the rolling average.
ROLLING_AVERAGE_WINDOW = 5

class TremorAnalyzer:
    """
    Encapsulates all logic for the tremor analysis application.
    This is a "spotless" object-oriented approach.
    """
    
    def __init__(self, port, baud, model_path, log_path, plot_path):
        print("Initializing Tremor Analyzer...")
        self.port = port
        self.baud = baud
        self.log_file = log_path
        self.plot_file = plot_path
        
        self.model = self._load_model(model_path)
        self.ser = self._connect_to_arduino()

    def _load_model(self, model_path):
        """Loads the trained ML model from disk."""
        try:
            model = joblib.load(model_path)
            print("ML model loaded successfully.")
            return model
        except FileNotFoundError:
            print(f"FATAL: Could not find model file '{model_path}'")
            return None

    def _connect_to_arduino(self):
        """Connects to the Arduino with clear error handling."""
        try:
            ser = serial.Serial(self.port, self.baud, timeout=1)
            print(f"Connected to Arduino on {self.port}.")
            print("Warming up... (Clearing serial buffer)")
            time.sleep(2) 
            ser.flushInput()
            return ser
        except serial.SerialException as e:
            print(f"\n--- FATAL ERROR ---")
            print(f"Could not connect to port '{self.port}'. Details: {e}")
            return None

    def _get_session_duration(self):
        """Gets a valid session duration from the user."""
        while True:
            try:
                duration = int(input("\nEnter session duration in seconds (e.g., 30): "))
                if duration > 0:
                    return duration
                print("Please enter a positive number.")
            except ValueError:
                print("Invalid input. Please enter a number.")

    def _log_session_data(self, session_max_amplitude):
        """Saves the new session data to the CSV log file."""
        file_exists = False
        try:
            with open(self.log_file, 'r') as f:
                file_exists = bool(f.read(1))
        except FileNotFoundError:
            pass # File doesn't exist, we'll create it

        try:
            with open(self.log_file, 'a', newline='') as f:
                writer = csv.writer(f)
                if not file_exists:
                    writer.writerow(['date', 'max_amplitude_mps2'])
                writer.writerow([date.today(), f"{session_max_amplitude:.4f}"])
            print(f"Today's result saved to '{self.log_file}'.")
        except PermissionError:
            print(f"Error: Could not write to log file. Is it open in Excel?")

    def _generate_trend_report(self, today_amplitude):
        """
        Loads all historical data and generates a "cutting-edge"
        trend report with a rolling average and a plot.
        """
        print("\n--- TREND ANALYSIS ---")
        try:
            df = pd.read_csv(self.log_file)
        except FileNotFoundError:
            print("This is your first session! Run another session tomorrow to compare.")
            return
        
        # --- 1. Advanced Statistics ---
        
        # Calculate the rolling average. 
        # min_periods=1 ensures it works even with < 5 days of data.
        df['rolling_avg'] = df['max_amplitude_mps2'].rolling(
            window=ROLLING_AVERAGE_WINDOW, min_periods=1
        ).mean()

        if len(df) > 1:
            # Get the *previous* rolling average
            previous_avg = df['rolling_avg'].iloc[-2]
            change_percent = ((today_amplitude - previous_avg) / previous_avg) * 100
            
            print(f"Today's Max Amplitude: {today_amplitude:.4f} m/s²")
            print(f"Your 5-Day Avg (Prev): {previous_avg:.4f} m/s²")

            if today_amplitude > previous_avg:
                print(f"Result: INCREASE of {change_percent:.1f}% vs. your 5-day average.")
            else:
                print(f"Result: IMPROVEMENT of {abs(change_percent):.1f}% vs. your 5-day average.")
        else:
            print("This is your first session! No trend data yet.")

        # --- 2. Visualization ---
        try:
            plt.figure(figsize=(10, 6))
            # Bar chart for daily values
            plt.bar(df['date'], df['max_amplitude_mps2'], 
                    color='lightblue', label='Daily Max Amplitude')
            
            # Line plot for the trend
            plt.plot(df['date'], df['rolling_avg'], 
                     color='red', marker='o', label=f'{ROLLING_AVERAGE_WINDOW}-Day Rolling Avg')
            
            plt.title('Patient Tremor Severity Trend')
            plt.ylabel('Max Amplitude (m/s²)')
            plt.xlabel('Date')
            plt.legend()
            plt.grid(True, which='both', linestyle='--', linewidth=0.5)
            plt.xticks(rotation=45)
            plt.tight_layout() # Fits plot nicely
            
            plt.savefig(self.plot_file)
            print(f"Trend graph saved to '{self.plot_file}'.")
        except Exception as e:
            print(f"Error: Could not generate plot. {e}")

    def run(self):
        """Main public method to run the entire analysis."""
        
        if not (self.model and self.ser):
            print("Analyzer is not properly initialized. Exiting.")
            return

        duration = self._get_session_duration()
        
        print(f"\nStarting {duration}-second recording session in 3...")
        time.sleep(1); print("2...")
        time.sleep(1); print("1...")
        time.sleep(1)
        print("\n--- RECORDING LIVE (Press Ctrl+C to stop early) ---")

        session_start_time = time.time()
        tremor_amplitudes = []
        prediction_window = []
        last_update_time = 0.0

        try:
            while time.time() - session_start_time < duration:
                if not self.ser.in_waiting > 0:
                    continue

                try:
                    line = self.ser.readline().decode('utf-8').strip()
                    features = [float(x) for x in line.split(',')]
                    if len(features) != 3: continue
                except Exception:
                    continue # Skip corrupted data

                # --- HEURISTIC IDLE OVERRIDE (Fix for Latency) ---
                raw_signal = features[2] # Index 2 is 'raw_signal'
                if raw_signal < IDLE_FORCE_THRESHOLD:
                    predicted_label = 'IDLE'
                else:
                    # Only run the model if not forced to IDLE
                    df = pd.DataFrame([features], columns=COLUMN_NAMES)
                    prediction = self.model.predict(df)[0]
                    predicted_label = LABEL_MAP[prediction]

                if predicted_label == 'TREMOR':
                    peak_amplitude = features[1] # Index 1 is 'peak_amplitude'
                    tremor_amplitudes.append(peak_amplitude)

                # --- Stable Display Logic ---
                prediction_window.append(predicted_label)
                current_time = time.time()
                if (current_time - last_update_time > DISPLAY_UPDATE_INTERVAL):
                    display_label = statistics.mode(prediction_window)
                    print(f"\rCurrent Activity: {display_label.ljust(20)}", end="")
                    prediction_window.clear()
                    last_update_time = current_time

        except KeyboardInterrupt:
            print("\n\nSession stopped manually.")
        except serial.SerialException:
            print("\n\nError: Arduino disconnected.")
        finally:
            self.ser.close()
            print("\n----------------------")

        # --- End-of-Session Report ---
        print("--- SESSION COMPLETE ---")
        if not tremor_amplitudes:
            print("No tremors were detected during this session.")
            return

        session_max_amplitude = np.max(tremor_amplitudes)
        self._log_session_data(session_max_amplitude)
        self._generate_trend_report(session_max_amplitude)


# --- Run the application ---
if __name__ == "__main__":
    analyzer = TremorAnalyzer(
        port=ARDUINO_PORT,
        baud=BAUD_RATE,
        model_path=MODEL_FILE,
        log_path=LOG_FILE,
        plot_path=PLOT_FILE
    )
    analyzer.run()