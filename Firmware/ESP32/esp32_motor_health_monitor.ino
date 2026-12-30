#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <PubSubClient.h>

#include <OneWire.h>
#include <DallasTemperature.h>

// Local configuration and credentials are kept outside version control.
#include "secrets.h"

// =====================================================
//                    SENSOR PINS
// =====================================================

#define DS18B20_PIN 4

#define ADXL_X_PIN 34
#define ADXL_Y_PIN 35
#define ADXL_Z_PIN 32

#define ACS712_PIN 33

// =====================================================
//                    MOTOR PINS
// =====================================================

#define ENA 25
#define IN1 26
#define IN2 27

// =====================================================
//                    OBJECTS
// =====================================================

OneWire oneWire(DS18B20_PIN);

DallasTemperature temperatureSensor(&oneWire);

WiFiClientSecure secureClient;

PubSubClient mqttClient(secureClient);

// =====================================================
//                MOTOR SAFETY THRESHOLDS
// =====================================================

const float MAX_TEMPERATURE_C = 33.0;

const float MAX_CURRENT_A = 1.5;

const int MAX_VIBRATION_X = 2500;
const int MAX_VIBRATION_Y = 2500;
const int MAX_VIBRATION_Z = 2500;

// =====================================================
//              RECOVERY THRESHOLDS
// =====================================================

const float RECOVER_TEMPERATURE_C = 32.0;
const float RECOVER_CURRENT_A = 1.0;

const int RECOVER_VIBRATION_X = 2400;
const int RECOVER_VIBRATION_Y = 2400;
const int RECOVER_VIBRATION_Z = 2400;

// Motor must remain safe for this long before restart
const unsigned long RECOVERY_TIME_MS = 5000;

// ACS712-5A sensitivity
const float ACS712_SENSITIVITY = 0.185;   // V/A

// These will be calculated automatically
float currentZeroVoltage = 2.5;
float adcDividerRatio = 0.5;

String faultReason = "";
bool motorRunning = false;
bool faultLatched = false;

bool faultActive = false;
bool faultEvent = false;

unsigned long safeSince = 0;
String activeFaultReason = "";

// =====================================================
//                 CONNECT TO WIFI
// =====================================================

void connectWiFi()
{
    Serial.println();
    Serial.println("Connecting to Wi-Fi...");

    WiFi.mode(WIFI_STA);
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

    while (WiFi.status() != WL_CONNECTED)
    {
        delay(500);
        Serial.print(".");
    }

    Serial.println();
    Serial.println("Wi-Fi connected!");

    Serial.print("IP address: ");
    Serial.println(WiFi.localIP());

    // Synchronize ESP32 clock using NTP
    Serial.println("Synchronizing time with NTP...");

    configTime(0, 0, "pool.ntp.org", "time.nist.gov");

    time_t now = time(nullptr);

    int attempts = 0;

    while (now < 1700000000 && attempts < 30)
    {
        delay(500);
        Serial.print(".");
        now = time(nullptr);
        attempts++;
    }

    Serial.println();

    if (now >= 1700000000)
    {
        Serial.println("Time synchronized successfully.");

        struct tm timeinfo;
        gmtime_r(&now, &timeinfo);

        Serial.print("Current UTC time: ");
        Serial.println(asctime(&timeinfo));
    }
    else
    {
        Serial.println("WARNING: Time synchronization failed.");
    }
}

// =====================================================
//                CONNECT TO AWS MQTT
// =====================================================

void connectAWS()
{
    while (!mqttClient.connected())
    {
        Serial.println();
        Serial.println("Connecting to AWS IoT...");

        Serial.print("AWS endpoint: ");
        Serial.println(AWS_IOT_ENDPOINT);

        Serial.print("Port: ");
        Serial.println(AWS_IOT_PORT);

        Serial.println("Testing TLS connection...");

        if (secureClient.connect(AWS_IOT_ENDPOINT, AWS_IOT_PORT))
        {
            Serial.println("TLS connection SUCCESS");

            secureClient.stop();

            Serial.println("Trying MQTT connection...");

            if (mqttClient.connect(THING_NAME))
            {
                Serial.println("AWS IoT MQTT connected!");
                return;
            }
            else
            {
                Serial.print("MQTT connection failed. State = ");
                Serial.println(mqttClient.state());
            }
        }
        else
        {
            Serial.println("TLS connection FAILED");

            char errorBuffer[200];

            int errorCode =
                secureClient.lastError(errorBuffer, sizeof(errorBuffer));

            Serial.print("TLS error code: ");
            Serial.println(errorCode);

            Serial.print("TLS error: ");
            Serial.println(errorBuffer);
        }

        delay(5000);
    }
}

void testTCPConnection()
{
    Serial.println();
    Serial.println("========================================");
    Serial.println("       AWS TCP CONNECTION TEST");
    Serial.println("========================================");

    WiFiClient tcpClient;

    Serial.print("Connecting to AWS on port 8883...");

    if (tcpClient.connect(AWS_IOT_ENDPOINT, 8883))
    {
        Serial.println(" SUCCESS");
        tcpClient.stop();
    }
    else
    {
        Serial.println(" FAILED");
        Serial.println("TCP connection to port 8883 could not be established.");
    }
}

// =====================================================
//                 MOTOR CONTROL
// =====================================================

void stopMotor(
    float temperature,
    float current,
    int x,
    int y,
    int z
)
{
    digitalWrite(IN1, LOW);
    digitalWrite(IN2, LOW);
    analogWrite(ENA, 0);

    motorRunning = false;
    faultLatched = true;
    faultActive = true;

    activeFaultReason = faultReason;

    safeSince = 0;

    Serial.println();
    Serial.println("!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!");
    Serial.println("          MOTOR STOPPED");
    Serial.println("     SAFETY LIMIT EXCEEDED");
    Serial.println("!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!");

    Serial.print("Fault reason: ");
    Serial.println(activeFaultReason);

    // Send the fault immediately
    publishFaultEvent(
        temperature,
        current,
        x,
        y,
        z
    );
}

void publishFaultEvent(
    float temperature,
    float current,
    int x,
    int y,
    int z
)
{
    char faultPayload[450];

    snprintf(
        faultPayload,
        sizeof(faultPayload),
        "{"
        "\"device\":\"%s\","
        "\"temperature\":%.2f,"
        "\"current\":%.3f,"
        "\"vibration_x\":%d,"
        "\"vibration_y\":%d,"
        "\"vibration_z\":%d,"
        "\"current_raw\":%d,"
        "\"current_voltage\":%.3f,"
        "\"motor_running\":false,"
        "\"fault\":true,"
        "\"fault_event\":true,"
        "\"fault_reason\":\"%s\""
        "}",
        THING_NAME,
        temperature,
        current,
        x,
        y,
        z,
        analogRead(ACS712_PIN),
        (analogRead(ACS712_PIN) / 4095.0) * 3.3,
        activeFaultReason.c_str()
    );

    Serial.println();
    Serial.println("========== FAULT EVENT ==========");
    Serial.println(faultPayload);
    Serial.println("=================================");

    if (mqttClient.publish(AWS_IOT_PUBLISH_TOPIC, faultPayload))
    {
        Serial.println("FAULT EVENT PUBLISHED SUCCESSFULLY");
    }
    else
    {
        Serial.println("FAULT EVENT PUBLISH FAILED");
    }
}

void restartMotor()
{
    digitalWrite(IN1, HIGH);
    digitalWrite(IN2, LOW);

    analogWrite(ENA, 180);

    motorRunning = true;
    faultLatched = false;
    faultActive = false;

    faultReason = "";
    activeFaultReason = "";

    safeSince = 0;

    Serial.println();
    Serial.println("================================");
    Serial.println("       CONDITIONS NORMAL");
    Serial.println("       MOTOR RESTARTED");
    Serial.println("================================");
}

// =====================================================
//                SAFETY CHECK
// =====================================================

bool checkSafetyThresholds(
    float temperature,
    float current,
    int x,
    int y,
    int z
)
{
    faultReason = "";

    // Temperature
    if (temperature >= MAX_TEMPERATURE_C)
    {
        faultReason += "TEMPERATURE ";
    }

    // Current in amperes
    if (abs(current) >= MAX_CURRENT_A)
    {
        faultReason += "CURRENT ";
    }

    // Vibration
    if (x >= MAX_VIBRATION_X)
    {
        faultReason += "VIBRATION_X ";
    }

    if (y >= MAX_VIBRATION_Y)
    {
        faultReason += "VIBRATION_Y ";
    }

    if (z >= MAX_VIBRATION_Z)
    {
        faultReason += "VIBRATION_Z ";
    }

    return faultReason.length() > 0;
}

void checkForRecovery(
    float temperature,
    float current,
    int x,
    int y,
    int z
)
{
    if (!faultActive)
    {
        return;
    }

    bool safeNow =
        temperature < RECOVER_TEMPERATURE_C &&
        abs(current) < RECOVER_CURRENT_A &&
        x < RECOVER_VIBRATION_X &&
        y < RECOVER_VIBRATION_Y &&
        z < RECOVER_VIBRATION_Z;

    if (safeNow)
    {
        if (safeSince == 0)
        {
            safeSince = millis();

            Serial.println();
            Serial.println("Conditions safe.");
            Serial.println("Waiting before motor restart...");
        }
        else if (millis() - safeSince >= RECOVERY_TIME_MS)
        {
            restartMotor();
        }
    }
    else
    {
        // Condition became unsafe again
        safeSince = 0;
    }
}

// =====================================================
//              CALIBRATE ACS712
// =====================================================

void calibrateACS712()
{
    Serial.println();
    Serial.println("Calibrating ACS712 zero-current voltage...");
    Serial.println("Motor is OFF during calibration.");

    const int samples = 500;

    long totalRaw = 0;

    for (int i = 0; i < samples; i++)
    {
        totalRaw += analogRead(ACS712_PIN);
        delay(2);
    }

    float averageRaw = totalRaw / (float)samples;

    float adcVoltage =
        (averageRaw / 4095.0) * 3.3;

    // The ACS712 zero-current output is approximately 2.5 V.
    // The divider ratio is therefore estimated automatically.
    adcDividerRatio =
        adcVoltage / 2.5;

    if (adcDividerRatio <= 0.05)
    {
        adcDividerRatio = 0.5;
    }

    currentZeroVoltage =
        adcVoltage / adcDividerRatio;

    Serial.print("ACS712 average ADC = ");
    Serial.println(averageRaw, 2);

    Serial.print("ADC voltage = ");
    Serial.println(adcVoltage, 3);

    Serial.print("Estimated divider ratio = ");
    Serial.println(adcDividerRatio, 3);

    Serial.print("ACS712 zero voltage = ");
    Serial.println(currentZeroVoltage, 3);

    Serial.println("ACS712 calibration complete.");
}

// =====================================================
//               READ ACS712 CURRENT
// =====================================================

float readCurrent()
{
    const int samples = 20;

    long totalRaw = 0;

    for (int i = 0; i < samples; i++)
    {
        totalRaw += analogRead(ACS712_PIN);
        delayMicroseconds(500);
    }

    float averageRaw =
        totalRaw / (float)samples;

    float adcVoltage =
        (averageRaw / 4095.0) * 3.3;

    float sensorVoltage =
        adcVoltage / adcDividerRatio;

    float current =
        (sensorVoltage - currentZeroVoltage)
        / ACS712_SENSITIVITY;

    return current;
}

// =====================================================
//                     SETUP
// =====================================================

void setup()
{
    Serial.begin(115200);

    delay(1000);

    Serial.println();
    Serial.println("========================================");
    Serial.println("       MOTOR HEALTH MONITORING");
    Serial.println("          AWS IoT + ESP32");
    Serial.println("========================================");

    temperatureSensor.begin();

    analogReadResolution(12);

    // -------------------------------
    // Motor OFF initially
    // -------------------------------

    pinMode(ENA, OUTPUT);
    pinMode(IN1, OUTPUT);
    pinMode(IN2, OUTPUT);

    digitalWrite(IN1, LOW);
    digitalWrite(IN2, LOW);
    analogWrite(ENA, 0);

    motorRunning = false;

    // -------------------------------
    // Wi-Fi
    // -------------------------------

    connectWiFi();

    // -------------------------------
    // TCP test
    // -------------------------------

    testTCPConnection();

    // -------------------------------
    // TLS
    // -------------------------------

    secureClient.setCACert(ROOT_CA);
    secureClient.setCertificate(DEVICE_CERTIFICATE);
    secureClient.setPrivateKey(PRIVATE_KEY);

    mqttClient.setServer(AWS_IOT_ENDPOINT, AWS_IOT_PORT);

    mqttClient.setBufferSize(512);

    connectAWS();

    // -------------------------------
    // ACS712 calibration
    // -------------------------------

    calibrateACS712();

    // -------------------------------
    // Start motor
    // -------------------------------

    digitalWrite(IN1, HIGH);
    digitalWrite(IN2, LOW);

    analogWrite(ENA, 180);

    motorRunning = true;

    Serial.println("Motor started.");

    Serial.println();
    Serial.println("System ready.");
}

// =====================================================
//                      LOOP
// =====================================================

void loop()
{
    // -------------------------------------------------
    // Make sure Wi-Fi is connected
    // -------------------------------------------------

    if (WiFi.status() != WL_CONNECTED)
    {
        Serial.println("Wi-Fi disconnected.");
        connectWiFi();
    }

    // -------------------------------------------------
    // Make sure MQTT is connected
    // -------------------------------------------------

    if (!mqttClient.connected())
    {
        connectAWS();
    }

    mqttClient.loop();

    // -------------------------------------------------
    // TEMPERATURE
    // -------------------------------------------------

    temperatureSensor.requestTemperatures();

    float temperature =
        temperatureSensor.getTempCByIndex(0);

    // -------------------------------------------------
    // ADXL335 VIBRATION
    // -------------------------------------------------

    int x = analogRead(ADXL_X_PIN);
    int y = analogRead(ADXL_Y_PIN);
    int z = analogRead(ADXL_Z_PIN);

    // -------------------------------------------------
    // ACS712 CURRENT SENSOR
    // -------------------------------------------------

    // -------------------------------------------------
    // ACS712 CURRENT
    // -------------------------------------------------

    float current = readCurrent();

    int currentRaw = analogRead(ACS712_PIN);

    float currentVoltage =
        (currentRaw / 4095.0) * 3.3;

    // =====================================================
    //                 SAFETY / RECOVERY
    // =====================================================

    // Motor currently running → check for new fault
    if (motorRunning)
    {
        if (checkSafetyThresholds(
            temperature,
            current,
            x,
            y,
            z))
        {
            stopMotor(
                temperature,
                current,
                x,
                y,
                z
            );
        }
    }

    // Motor stopped because of fault → check for recovery
    else if (faultActive)
    {
        checkForRecovery(
            temperature,
            current,
            x,
            y,
            z
        );
    }

    // -------------------------------------------------
    // PRINT DATA TO SERIAL MONITOR
    // -------------------------------------------------

    Serial.println();
    Serial.println("----------------------------------------");

    Serial.print("Motor ID      : ");
    Serial.println(THING_NAME);

    Serial.print("Temperature   : ");
    Serial.print(temperature);
    Serial.println(" °C");

    Serial.print("Vibration X   : ");
    Serial.println(x);

    Serial.print("Vibration Y   : ");
    Serial.println(y);

    Serial.print("Vibration Z   : ");
    Serial.println(z);

    Serial.print("Current Raw   : ");
    Serial.println(currentRaw);

    Serial.print("Current Volt  : ");
    Serial.print(currentVoltage, 3);
    Serial.println(" V");

    // -------------------------------------------------
    // CREATE JSON PAYLOAD
    // -------------------------------------------------

    bool fault = faultActive;
    bool newFaultEvent = faultEvent;

    String reasonToSend = "";

    if (faultActive)
    {
        reasonToSend = activeFaultReason;
    }

    char payload[450];
    char faultPayload[450];

    snprintf(
        payload,
        sizeof(payload),
        "{"
        "\"device\":\"%s\","
        "\"temperature\":%.2f,"
        "\"current\":%.3f,"
        "\"vibration_x\":%d,"
        "\"vibration_y\":%d,"
        "\"vibration_z\":%d,"
        "\"current_raw\":%d,"
        "\"current_voltage\":%.3f,"
        "\"motor_running\":%s,"
        "\"fault\":%s,"
        "\"fault_event\":%s,"
        "\"fault_reason\":\"%s\""
        "}",
        THING_NAME,
        temperature,
        current,
        x,
        y,
        z,
        currentRaw,
        currentVoltage,
        motorRunning ? "true" : "false",
        fault ? "true" : "false",
        newFaultEvent ? "true" : "false",
        reasonToSend.c_str()
    );

    // -------------------------------------------------
    // PUBLISH TO AWS
    // -------------------------------------------------

    Serial.println();
    Serial.print("Publishing to ");
    Serial.println(AWS_IOT_PUBLISH_TOPIC);

    Serial.println("Payload:");
    Serial.println(payload);

    bool published =
        mqttClient.publish(
            AWS_IOT_PUBLISH_TOPIC,
            payload
        );

    if (published)
    {
        Serial.println("Publish SUCCESS");

        // Clear the event ONLY after successful publication
        faultEvent = false;
    }
    else
    {
        Serial.println("Publish FAILED");

        // Keep faultEvent = true so it can be sent again
    }

    // -------------------------------------------------
    // WAIT
    // -------------------------------------------------

    delay(2000);
}