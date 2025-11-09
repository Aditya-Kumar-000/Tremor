import pandas as pd
from sklearn.model_selection import train_test_split
from sklearn.ensemble import RandomForestClassifier
from sklearn.metrics import accuracy_score, classification_report
import joblib

# --- 1. Configuration ---

# File names of your collected data
# (Make sure these match the files you saved!)
IDLE_FILE = 'idle_data.csv'
NORMAL_FILE = 'normal_data.csv'
TREMOR_FILE = 'tremor_data.csv'

# Define the names for our data columns
COLUMN_NAMES = ['filtered_signal', 'peak_amplitude', 'raw_signal']

# Define our labels
LABEL_IDLE = 0
LABEL_NORMAL = 1
LABEL_TREMOR = 2

# The filename for our final, saved model
SAVED_MODEL_NAME = 'tremor_model.joblib'

# --- 2. Load and Prepare Data ---

print("Loading data...")

try:
    # Load each CSV file into a pandas DataFrame
    df_idle = pd.read_csv(IDLE_FILE, header=None, names=COLUMN_NAMES)
    df_normal = pd.read_csv(NORMAL_FILE, header=None, names=COLUMN_NAMES)
    df_tremor = pd.read_csv(TREMOR_FILE, header=None, names=COLUMN_NAMES)
except FileNotFoundError as e:
    print(f"Error: {e}")
    print("Please make sure your .csv files are in the same folder as this script.")
    exit()

# Add the 'label' column to each DataFrame
df_idle['label'] = LABEL_IDLE
df_normal['label'] = LABEL_NORMAL
df_tremor['label'] = LABEL_TREMOR

# Combine all three dataframes into one large dataset
print("Combining datasets...")
df_combined = pd.concat([df_idle, df_normal, df_tremor], ignore_index=True)

# --- 3. Define Features (X) and Target (y) ---

# Features (X) are the sensor data columns
X = df_combined[COLUMN_NAMES]

# Target (y) is the 'label' column we created
y = df_combined['label']

print(f"Total data points loaded: {len(df_combined)}")

# --- 4. Split Data for Training and Testing ---

# We'll use 80% of the data to train the model, and 20% to test it.
X_train, X_test, y_train, y_test = train_test_split(
    X, y, 
    test_size=0.2,  # 20% for testing
    random_state=42 # 'random_state' ensures we get the same split every time
)

print("Data split into 80% training and 20% testing sets.")

# --- 5. Train the Random Forest Model ---

print("Training the Random Forest model... (This may take a moment)")

# Here is our "high end / low complexity" model
# n_estimators=100 means it's an ensemble of 100 decision trees.
model = RandomForestClassifier(n_estimators=100, random_state=42)

# Train the model on our 80% training data
model.fit(X_train, y_train)

print("Model training complete.")

# --- 6. Evaluate the Model ---

print("Evaluating model performance...")

# Use the trained model to make predictions on the 20% test data
y_pred = model.predict(X_test)

# Check how many predictions were correct
accuracy = accuracy_score(y_test, y_pred)

print("\n--- MODEL ACCURACY REPORT ---")
print(f"Accuracy: {accuracy * 100:.2f}%")
print("\nDetailed Classification Report:")
# This shows how well it did on each specific label
print(classification_report(y_test, y_pred, target_names=['Idle (0)', 'Normal (1)', 'Tremor (2)']))

# --- 7. Save the Model ---

print("Saving trained model...")

# Save the entire trained model to a single file
joblib.dump(model, SAVED_MODEL_NAME)

print("\n--- SUCCESS ---")
print(f"Model successfully trained and saved as '{SAVED_MODEL_NAME}'")