#include <WiFi.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <LiquidCrystal_I2C.h>
#include <SPI.h>
#include <MFRC522.h>
#include <Keypad.h>

// WiFi Configuration
const char* ssid = "Redmi A3";
const char* password = "pasan123";

// API Configuration
const char* apiEndpoint = "http://your-api-server.com/api/maintenance";

// Pin Definitions (No Conflicts)
#define RFID_SS_PIN 5       // RFID SDA
#define RFID_RST_PIN 2      // RFID Reset
#define RELAY_PIN 15        // Relay Control
#define BUZZER_PIN 4        // Buzzer
#define LCD_SDA_PIN 21      // I2C SDA for LCD
#define LCD_SCL_PIN 22      // I2C SCL for LCD
// RFID SPI Pins (Hardware SPI)
// MOSI = GPIO23, MISO = GPIO19, SCK = GPIO18

// Keypad Configuration (4x4 Matrix)
const byte ROWS = 4;
const byte COLS = 4;
char keys[ROWS][COLS] = {
  {'1','2','3','A'},
  {'4','5','6','B'},
  {'7','8','9','C'},
  {'*','0','#','D'}
};
byte rowPins[ROWS] = {13, 12, 14, 27};    // R1, R2, R3, R4
byte colPins[COLS] = {26, 25, 33, 32};    // C1, C2, C3, C4

// Component Initialization
Keypad keypad = Keypad(makeKeymap(keys), rowPins, colPins, ROWS, COLS);
LiquidCrystal_I2C lcd(0x27, 16, 2);
MFRC522 rfid(RFID_SS_PIN, RFID_RST_PIN);

// System States
enum SystemState {
  RUNNING,
  BREAKDOWN,
  MAINTENANCE
};

// Global Variables
SystemState currentState = RUNNING;
String keypadInput = "";
String firstRfidCard = "";
String secondRfidCard = "";
bool relayStatus = false;
unsigned long lastRfidTime = 0;
const unsigned long rfidDebounceTime = 1000; // 1 second debounce

// Function Declarations
void setupWiFi();
void setupComponents();
void displayMessage(String line1, String line2 = "");
void playBuzzer(int duration = 100, int times = 1);
void handleKeypad();
void handleRFID();
void processKeypadInput(String input);
void processRFID(String cardId);
void controlRelay(bool state);
void sendApiCall(String rfidCard);
void resetSystem();
String readRFIDCard();

void setup() {
  Serial.begin(9600);
  Serial.println("ESP32 IoT Maintenance System Starting...");
  
  setupComponents();
  setupWiFi();
  
  // System Ready - Default State
  currentState = RUNNING;
  controlRelay(false); // Relay OFF by default
  displayMessage("Running", "Ready");
  playBuzzer(200, 2); // Startup sound
  
  Serial.println("System initialized - State: RUNNING, Relay: OFF");
}

void loop() {
  handleKeypad();
  handleRFID();
  delay(50);
}

void setupComponents() {
  // Initialize pins
  pinMode(RELAY_PIN, OUTPUT);
  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(RELAY_PIN, LOW);  // Relay OFF
  digitalWrite(BUZZER_PIN, LOW); // Buzzer OFF
  
  // Initialize I2C for LCD
  Wire.begin(LCD_SDA_PIN, LCD_SCL_PIN);
  
  // Initialize LCD
  lcd.init();
  lcd.backlight();
  displayMessage("System Starting", "Please wait...");
  
  // Initialize SPI for RFID
  SPI.begin();
  rfid.PCD_Init();
  
  Serial.println("All components initialized");
}

void setupWiFi() {
  WiFi.begin(ssid, password);
  displayMessage("Connecting WiFi", "Please wait...");
  
  int attempts = 0;
  while (WiFi.status() != WL_CONNECTED && attempts < 30) {
    delay(500);
    Serial.print(".");
    attempts++;
  }
  
  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("\nWiFi Connected!");
    Serial.print("IP: ");
    Serial.println(WiFi.localIP());
    displayMessage("WiFi Connected", WiFi.localIP().toString());
    delay(2000);
  } else {
    Serial.println("\nWiFi Connection Failed!");
    displayMessage("WiFi Failed", "Check settings");
    delay(2000);
  }
}

void displayMessage(String line1, String line2) {
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print(line1.substring(0, 16));
  if (line2.length() > 0) {
    lcd.setCursor(0, 1);
    lcd.print(line2.substring(0, 16));
  }
}

void playBuzzer(int duration, int times) {
  for (int i = 0; i < times; i++) {
    digitalWrite(BUZZER_PIN, HIGH);
    delay(duration);
    digitalWrite(BUZZER_PIN, LOW);
    if (i < times - 1) {
      delay(100);
    }
  }
}

void handleKeypad() {
  char key = keypad.getKey();
  
  if (key) {
    playBuzzer(50); // Key press sound
    Serial.print("Key pressed: ");
    Serial.println(key);
    
    if (key == '#' || key == '*') {
      if (keypadInput.length() > 0) {
        processKeypadInput(keypadInput + key);
        keypadInput = "";
      }
    } else {
      keypadInput += key;
      displayMessage("Input: " + keypadInput, "Press # or * end");
    }
  }
}

void processKeypadInput(String input) {
  Serial.println("Processing keypad input: " + input);
  
  if (input == "2222*") {
    // Scenario 1: Turn ON relay
    if (currentState == RUNNING) {
      controlRelay(true);
      currentState = BREAKDOWN;
      displayMessage("Breakdown", "Relay ON");
      playBuzzer(100, 3);
      Serial.println("Scenario 1 activated - Breakdown mode");
    }
  }
  else if (input == "1111*") {
    // Scenario 2: Turn ON relay
    if (currentState == RUNNING) {
      controlRelay(true);
      currentState = BREAKDOWN;
      displayMessage("Breakdown", "Relay ON");
      playBuzzer(100, 3);
      Serial.println("Scenario 2 activated - Breakdown mode");
    }
  }
  else if (input == "0000*") {
    // Scenario 4: System Reset
    resetSystem();
  }
  else {
    // Invalid input
    displayMessage("Invalid Code", "Try again");
    playBuzzer(500, 1); // Error sound
    delay(2000);
    updateCurrentDisplay();
  }
}

void handleRFID() {
  // Scenario 3: Cannot read RFID when system is "Running"
  if (currentState == RUNNING) {
    return;
  }
  
  // Debounce check
  if (millis() - lastRfidTime < rfidDebounceTime) {
    return;
  }
  
  String cardId = readRFIDCard();
  if (cardId.length() > 0) {
    processRFID(cardId);
    lastRfidTime = millis();
  }
}

String readRFIDCard() {
  if (!rfid.PICC_IsNewCardPresent() || !rfid.PICC_ReadCardSerial()) {
    return "";
  }
  
  String cardId = "";
  for (byte i = 0; i < rfid.uid.size; i++) {
    cardId += String(rfid.uid.uidByte[i] < 0x10 ? "0" : "");
    cardId += String(rfid.uid.uidByte[i], HEX);
  }
  cardId.toUpperCase();
  
  rfid.PICC_HaltA();
  rfid.PCD_StopCrypto1();
  
  Serial.println("RFID Card read: " + cardId);
  playBuzzer(100, 1); // RFID read sound
  
  return cardId;
}

void processRFID(String cardId) {
  switch (currentState) {
    case BREAKDOWN:
      // First RFID tap - Turn OFF relay
      firstRfidCard = cardId;
      controlRelay(false);
      currentState = MAINTENANCE;
      displayMessage("Maintaine", "Relay OFF");
      sendApiCall(cardId);
      playBuzzer(200, 2);
      Serial.println("First RFID tap - Maintenance mode");
      break;
      
    case MAINTENANCE:
      if (cardId == firstRfidCard) {
        // Same RFID - Back to Running (Scenario 1)
        currentState = RUNNING;
        displayMessage("Running", "Ready");
        sendApiCall(cardId);
        playBuzzer(100, 1);
        Serial.println("Same RFID - Back to Running (Scenario 1)");
        firstRfidCard = "";
        secondRfidCard = "";
      } else {
        // Different RFID - Stay in Maintenance (Scenario 2)
        secondRfidCard = cardId;
        displayMessage("Maintaine", "Different RFID");
        sendApiCall(cardId);
        playBuzzer(300, 1);
        Serial.println("Different RFID - Still Maintenance (Scenario 2)");
        delay(2000);
        
        // Wait for first RFID again to go back to Running
        displayMessage("Maintaine", "Use 1st RFID");
      }
      break;
      
    default:
      break;
  }
}

void controlRelay(bool state) {
  relayStatus = state;
  digitalWrite(RELAY_PIN, state ? HIGH : LOW);
  
  if (state) {
    Serial.println("🔴 RELAY ON - 230V BULB ON");
  } else {
    Serial.println("🟢 RELAY OFF - 230V BULB OFF");
  }
}

void sendApiCall(String rfidCard) {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("WiFi not connected - API call skipped");
    return;
  }
  
  HTTPClient http;
  http.begin(apiEndpoint);
  http.addHeader("Content-Type", "application/json");
  
  // Create JSON payload
  StaticJsonDocument<300> jsonDoc;
  jsonDoc["status"] = 1;
  jsonDoc["rfid"] = rfidCard;
  jsonDoc["timestamp"] = millis();
  jsonDoc["current_state"] = getStateName(currentState);
  jsonDoc["relay_status"] = relayStatus;
  jsonDoc["device_id"] = "ESP32_MAINTENANCE_001";
  
  String jsonString;
  serializeJson(jsonDoc, jsonString);
  
  Serial.println("Sending API call:");
  Serial.println(jsonString);
  
  int httpResponseCode = http.POST(jsonString);
  
  if (httpResponseCode > 0) {
    String response = http.getString();
    Serial.println("API Response Code: " + String(httpResponseCode));
    Serial.println("API Response: " + response);
  } else {
    Serial.println("API call failed. Error: " + String(httpResponseCode));
  }
  
  http.end();
}

String getStateName(SystemState state) {
  switch (state) {
    case RUNNING: return "RUNNING";
    case BREAKDOWN: return "BREAKDOWN";
    case MAINTENANCE: return "MAINTENANCE";
    default: return "UNKNOWN";
  }
}

void resetSystem() {
  Serial.println("System Reset initiated");
  
  currentState = RUNNING;
  controlRelay(false); // Ensure relay is OFF
  firstRfidCard = "";
  secondRfidCard = "";
  keypadInput = "";
  
  displayMessage("System Reset", "Initializing...");
  playBuzzer(100, 4);
  delay(2000);
  
  displayMessage("Running", "Ready");
  Serial.println("System Reset completed - State: RUNNING, Relay: OFF");
}

void updateCurrentDisplay() {
  switch (currentState) {
    case RUNNING:
      displayMessage("Running", "Ready");
      break;
    case BREAKDOWN:
      displayMessage("Breakdown", "Relay ON");
      break;
    case MAINTENANCE:
      displayMessage("Maintaine", "Relay OFF");
      break;
  }
}