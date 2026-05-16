#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <ESP32Encoder.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <BLE2902.h>
#include <ArduinoJson.h>

#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_RESET    -1
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

// L298N Pins
#define IN1 32
#define IN2 33
#define IN3 27 // Updated from 34
#define IN4 13 // Updated from 35

// PWM Channels
#define PWM_CH_IN1 0
#define PWM_CH_IN2 1
#define PWM_CH_IN3 2
#define PWM_CH_IN4 3
#define PWM_FREQ 5000
#define PWM_RES 8

// Encoders
ESP32Encoder encoder1;
ESP32Encoder encoder2;

// BLE
BLEServer* pServer = NULL;
BLECharacteristic* pStatusChar = NULL;
BLECharacteristic* pCmdChar = NULL;
bool deviceConnected = false;

#define SERVICE_UUID        "19b10000-e8f2-537e-4f6c-d104768a1214"
#define STATUS_CHAR_UUID    "19b10001-e8f2-537e-4f6c-d104768a1214"
#define CMD_CHAR_UUID       "19b10002-e8f2-537e-4f6c-d104768a1214"

// Control modes
enum ControlMode { MANUAL, TARGET };
ControlMode currentMode = MANUAL;

// Targets
long target1 = 0;
long target2 = 0;

// Motor speeds (-255 to 255)
int m1Speed = 0;
int m2Speed = 0;

// PID constants for proportional control
float Kp1 = 2.0;
float Kp2 = 2.0;
int maxSpeed = 255;
int deadband = 10;

// Status update timer
unsigned long lastStatusUpdate = 0;

// Debug info
String lastCmdStr = "None";

void setMotor1(int speed) {
  if (speed > 255) speed = 255;
  if (speed < -255) speed = -255;
  if (speed > 0) {
    ledcWrite(PWM_CH_IN1, speed);
    ledcWrite(PWM_CH_IN2, 0);
  } else if (speed < 0) {
    ledcWrite(PWM_CH_IN1, 0);
    ledcWrite(PWM_CH_IN2, -speed);
  } else {
    ledcWrite(PWM_CH_IN1, 0);
    ledcWrite(PWM_CH_IN2, 0);
  }
}

void setMotor2(int speed) {
  if (speed > 255) speed = 255;
  if (speed < -255) speed = -255;
  if (speed > 0) {
    ledcWrite(PWM_CH_IN3, speed);
    ledcWrite(PWM_CH_IN4, 0);
  } else if (speed < 0) {
    ledcWrite(PWM_CH_IN3, 0);
    ledcWrite(PWM_CH_IN4, -speed);
  } else {
    ledcWrite(PWM_CH_IN3, 0);
    ledcWrite(PWM_CH_IN4, 0);
  }
}

class MyServerCallbacks: public BLEServerCallbacks {
    void onConnect(BLEServer* pServer) {
      deviceConnected = true;
    }
    void onDisconnect(BLEServer* pServer) {
      deviceConnected = false;
      // Stop motors on disconnect for safety
      currentMode = MANUAL;
      m1Speed = 0;
      m2Speed = 0;
      setMotor1(0);
      setMotor2(0);
      BLEDevice::startAdvertising(); // restart advertising
    }
};

std::string rxBuffer = "";

class MyCmdCallbacks: public BLECharacteristicCallbacks {
    void onWrite(BLECharacteristic *pCharacteristic) {
      std::string rxValue = pCharacteristic->getValue();
      if (rxValue.length() > 0) {
        rxBuffer += rxValue;
        
        size_t pos;
        while ((pos = rxBuffer.find('\n')) != std::string::npos) {
          std::string line = rxBuffer.substr(0, pos);
          rxBuffer.erase(0, pos + 1);
          
          if (line.length() == 0) continue;
          
          Serial.print("BLE Parse Line: ");
          Serial.println(line.c_str());

          JsonDocument doc;
          DeserializationError error = deserializeJson(doc, line);
          if (!error) {
            String cmd = doc["cmd"] | "";
            int val = doc["val"] | 0;
            lastCmdStr = cmd + " " + String(val);
            Serial.print("BLE Parsed Cmd: "); Serial.println(lastCmdStr);
            
            if (cmd == "m1") {
              currentMode = MANUAL;
              m1Speed = val;
            } else if (cmd == "m2") {
              currentMode = MANUAL;
              m2Speed = val;
            } else if (cmd == "stop") {
              currentMode = MANUAL;
              m1Speed = 0;
              m2Speed = 0;
            } else if (cmd == "target") {
              currentMode = TARGET;
              target1 = doc["t1"] | encoder1.getCount();
              target2 = doc["t2"] | encoder2.getCount();
              lastCmdStr = "Tgt " + String(target1) + "," + String(target2);
              Serial.println("BLE Parsed Cmd: " + lastCmdStr);
            } else if (cmd == "zero") {
              encoder1.clearCount();
              encoder2.clearCount();
              target1 = 0;
              target2 = 0;
              lastCmdStr = "Zero Encoders";
              Serial.println("BLE Parsed Cmd: Zeroed");
            }
          } else {
            Serial.print("JSON Parse Error: ");
            Serial.println(error.c_str());
          }
        }
        
        if (rxBuffer.length() > 256) {
          Serial.println("Buffer overflow, clearing...");
          rxBuffer = "";
        }
      }
    }
};

void setup() {
  Serial.begin(115200);

  // Initialize OLED
  Wire.begin(21, 22);
  if(!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println(F("SSD1306 allocation failed"));
    for(;;);
  }
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0,0);
  display.println("Crane System");
  display.println("Initializing...");
  display.display();

  // Initialize Encoders
  ESP32Encoder::useInternalWeakPullResistors = puType::up;
  encoder1.attachHalfQuad(12, 14); // Fixed pin 12
  encoder2.attachHalfQuad(25, 26);
  encoder1.clearCount();
  encoder2.clearCount();

  // Initialize PWM
  ledcSetup(PWM_CH_IN1, PWM_FREQ, PWM_RES);
  ledcSetup(PWM_CH_IN2, PWM_FREQ, PWM_RES);
  ledcSetup(PWM_CH_IN3, PWM_FREQ, PWM_RES);
  ledcSetup(PWM_CH_IN4, PWM_FREQ, PWM_RES);
  
  ledcAttachPin(IN1, PWM_CH_IN1);
  ledcAttachPin(IN2, PWM_CH_IN2);
  ledcAttachPin(IN3, PWM_CH_IN3);
  ledcAttachPin(IN4, PWM_CH_IN4);

  // Initialize BLE
  BLEDevice::setMTU(512);
  BLEDevice::init("Crane_ESP32_v2");
  pServer = BLEDevice::createServer();
  pServer->setCallbacks(new MyServerCallbacks());

  BLEService *pService = pServer->createService(SERVICE_UUID);

  pStatusChar = pService->createCharacteristic(
                      STATUS_CHAR_UUID,
                      BLECharacteristic::PROPERTY_READ   |
                      BLECharacteristic::PROPERTY_NOTIFY
                    );
  pStatusChar->addDescriptor(new BLE2902());

  pCmdChar = pService->createCharacteristic(
                      CMD_CHAR_UUID,
                      BLECharacteristic::PROPERTY_WRITE |
                      BLECharacteristic::PROPERTY_WRITE_NR
                    );
  pCmdChar->setCallbacks(new MyCmdCallbacks());

  pService->start();
  BLEAdvertising *pAdvertising = BLEDevice::getAdvertising();
  pAdvertising->addServiceUUID(SERVICE_UUID);
  pAdvertising->setScanResponse(true);
  BLEDevice::startAdvertising();

  display.clearDisplay();
  display.setCursor(0,0);
  display.println("Crane Ready");
  display.println("Waiting for BLE...");
  display.display();
}

void loop() {
  long e1Count = encoder1.getCount();
  long e2Count = encoder2.getCount();

  if (currentMode == TARGET) {
    long err1 = target1 - e1Count;
    long err2 = target2 - e2Count;

    if (abs(err1) > deadband) {
      m1Speed = Kp1 * err1;
      if (m1Speed > maxSpeed) m1Speed = maxSpeed;
      if (m1Speed < -maxSpeed) m1Speed = -maxSpeed;
      // Minimum speed to overcome friction
      if (m1Speed > 0 && m1Speed < 60) m1Speed = 60;
      if (m1Speed < 0 && m1Speed > -60) m1Speed = -60;
    } else {
      m1Speed = 0;
    }

    if (abs(err2) > deadband) {
      m2Speed = Kp2 * err2;
      if (m2Speed > maxSpeed) m2Speed = maxSpeed;
      if (m2Speed < -maxSpeed) m2Speed = -maxSpeed;
      // Minimum speed to overcome friction
      if (m2Speed > 0 && m2Speed < 60) m2Speed = 60;
      if (m2Speed < 0 && m2Speed > -60) m2Speed = -60;
    } else {
      m2Speed = 0;
    }

    if (m1Speed == 0 && m2Speed == 0) {
      // Reached target
      currentMode = MANUAL;
    }
  }

  setMotor1(m1Speed);
  setMotor2(m2Speed);

  // Update OLED and BLE periodically
  if (millis() - lastStatusUpdate > 100) { // 10Hz update
    lastStatusUpdate = millis();

    // Update OLED
    display.clearDisplay();
    display.setCursor(0,0);
    display.println("--- Crane Status ---");
    display.print("BLE: "); display.println(deviceConnected ? "Connected" : "Disconnected");
    display.print("Cmd: "); display.println(lastCmdStr);
    display.print("E1(H):"); display.print(e1Count); display.print(" M:"); display.println(m1Speed);
    display.print("E2(B):"); display.print(e2Count); display.print(" M:"); display.println(m2Speed);
    if (currentMode == TARGET) {
      display.print("T1:"); display.print(target1); display.print(" T2:"); display.println(target2);
    }
    display.display();

    // Serial Debug output at 10Hz
    Serial.printf("Status -> BLE:%d, Mode:%s, M1:%d(E:%ld), M2:%d(E:%ld), Cmd:%s\n", 
      deviceConnected, currentMode == MANUAL ? "MANUAL" : "TARGET", m1Speed, e1Count, m2Speed, e2Count, lastCmdStr.c_str());

    // Send BLE Status
    if (deviceConnected) {
      JsonDocument doc;
      doc["e1"] = e1Count;
      doc["e2"] = e2Count;
      doc["m1"] = m1Speed;
      doc["m2"] = m2Speed;
      doc["mode"] = currentMode == MANUAL ? "manual" : "target";
      
      String statusStr;
      serializeJson(doc, statusStr);
      statusStr += "\n";
      
      int chunkSize = 20;
      for (int i = 0; i < statusStr.length(); i += chunkSize) {
        String chunk = statusStr.substring(i, i + chunkSize);
        pStatusChar->setValue((uint8_t*)chunk.c_str(), chunk.length());
        pStatusChar->notify();
        delay(10); // Give the BLE stack some time between chunks
      }
    }
  }
}