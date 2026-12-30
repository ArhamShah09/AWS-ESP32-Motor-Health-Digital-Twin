# ESP32-Based Motor Health Monitoring and Cloud Digital Twin Using AWS

An ESP32-based IoT motor monitoring and protection system integrated with Amazon Web Services (AWS). The prototype measures temperature, current, and three-axis vibration, applies local safety and recovery logic, and publishes telemetry to AWS IoT Core. Cloud functions store time-stamped readings, issue fault notifications, and expose the latest motor state through an HTTP API.

**Course:** Advanced Cloud Computing (BECE355L)  
**Semester:** 5  
**Institution:** Vellore Institute of Technology, Chennai  
**Project team:** Shah Arham Hardik (24BEC1188), N. V. Rithvik (24BEC1139)

## Project Overview

The physical asset is an RS-555 DC motor identified as `Motor01`. An ESP32 reads the connected sensors and controls the motor through an L298N driver. When a configured safety threshold is exceeded, the ESP32 stops the motor locally; recovery is allowed only after all readings remain below their recovery limits for a continuous safe interval.

The ESP32 sends JSON telemetry to AWS IoT Core using MQTT over TLS and X.509 device authentication. An IoT Rule forwards messages to a Lambda function, which stores time-stamped records in DynamoDB and publishes fault notifications through SNS. API Gateway exposes a `GET /motor` endpoint backed by a second Lambda function that returns the latest stored motor state.

The implemented digital twin is a **lightweight, data-backed cloud representation** of the physical motor. It is not a physics-based simulation and does not use AWS IoT TwinMaker.

## System Architecture

![AWS ESP32 Motor Health Digital Twin Architecture](Architecture/AWS_ESP32_Motor_Health_Digital_Twin.png)

### Telemetry ingestion flow

1. **Sensing:** DS18B20 measures temperature; ACS712-5A provides current-related readings; ADXL335 provides three analog vibration-axis readings.
2. **Local control:** ESP32 evaluates the readings and controls the RS-555 DC motor through an L298N motor driver.
3. **Secure messaging:** ESP32 publishes JSON telemetry to AWS IoT Core on the MQTT topic `motor/data` using TLS and X.509 authentication.
4. **Event processing:** AWS IoT Rule `MotorHealthRule` invokes `MotorHealthProcessor` Lambda.
5. **Persistence and logs:** Lambda writes time-stamped motor records to DynamoDB table `MotorHealth`; execution details are available in CloudWatch.
6. **Fault notifications:** On a new fault event, Lambda publishes a notification through SNS topic `MotorAlert`.

### Digital-twin query flow

A client calls `GET /motor` through API Gateway. The `MotorHealthAPI` Lambda queries DynamoDB and returns the latest `Motor01` record as JSON. This read path is separate from telemetry ingestion.

## Hardware

| Component | Purpose |
|---|---|
| ESP32 | Sensor acquisition, local safety logic, Wi-Fi and MQTT |
| RS-555 DC motor | Monitored physical asset |
| DS18B20 | Temperature sensing |
| ACS712-5A | Current sensing |
| ADXL335 | Three-axis analog vibration sensing |
| L298N | Motor driver |
| Power supply and interconnects | Hardware power and wiring |

### ESP32 pin assignments from the supplied firmware

| Signal | ESP32 pin |
|---|---:|
| DS18B20 data | GPIO 4 |
| ADXL335 X | GPIO 34 |
| ADXL335 Y | GPIO 35 |
| ADXL335 Z | GPIO 32 |
| ACS712 output | GPIO 33 |
| L298N ENA | GPIO 25 |
| L298N IN1 | GPIO 26 |
| L298N IN2 | GPIO 27 |

## Local Safety and Recovery Logic

The firmware uses the following demonstration thresholds:

| Parameter | Stop threshold | Recovery threshold |
|---|---:|---:|
| Temperature | ≥ 33 °C | < 32 °C |
| Absolute current | ≥ 1.5 A | < 1.0 A |
| Vibration X raw ADC | ≥ 2500 | < 2400 |
| Vibration Y raw ADC | ≥ 2500 | < 2400 |
| Vibration Z raw ADC | ≥ 2500 | < 2400 |

After a fault, all readings must remain below their recovery thresholds continuously for 5 seconds before the motor restarts.

**Measurement limitation:** The ADXL335 values in this firmware are raw ADC readings, not calibrated acceleration in g. The thresholds are prototype demonstration values and are not certified industrial motor-protection limits.

## AWS Services

| Service | Role |
|---|---|
| AWS IoT Core | Secure MQTT device connection and telemetry ingestion |
| AWS IoT Rule | Routes `motor/data` messages to Lambda |
| AWS Lambda – `MotorHealthProcessor` | Processes telemetry, writes DynamoDB records and triggers fault notifications |
| Amazon DynamoDB – `MotorHealth` | Stores time-stamped motor state records |
| Amazon SNS – `MotorAlert` | Sends fault notifications |
| Amazon CloudWatch | Lambda logs and operational troubleshooting |
| Amazon API Gateway | Exposes `GET /motor` |
| AWS Lambda – `MotorHealthAPI` | Retrieves the latest stored motor record |

## Repository Structure

```text
AWS-ESP32-Motor-Health-Digital-Twin/
├── Firmware/
│   └── ESP32/
│       ├── esp32_motor_health_monitor.ino
│       └── secrets.example.h
├── AWS/
│   └── Lambda/
│       └── MotorHealthProcessor.py
├── Architecture/
│   └── AWS_ESP32_Motor_Health_Digital_Twin.png
├── Documentation/
│   └── Final_Project_Report.docx
├── .gitignore
└── README.md
```

## Setup

### 1. ESP32 firmware

Install the Arduino libraries used by the sketch:

- PubSubClient
- OneWire
- DallasTemperature

The ESP32 Arduino core supplies Wi-Fi, secure-client, and time synchronization functionality.

1. Open `Firmware/ESP32/esp32_motor_health_monitor.ino`.
2. Copy `secrets.example.h` to a local file named `secrets.h`.
3. Fill in your own Wi-Fi SSID/password, AWS IoT endpoint, Amazon Root CA, device certificate, and matching private key in `secrets.h`.
4. Keep `secrets.h` out of Git. It is listed in `.gitignore`.
5. Confirm the AWS IoT certificate is active and its policy permits the required connection and publish action for the device/topic.
6. Upload the sketch to the ESP32.

Do not paste real credentials into the public source file or commit certificates/private keys.

### 2. Lambda function

`AWS/Lambda/MotorHealthProcessor.py` is the supplied telemetry-processing Lambda code with the SNS topic ARN moved to an environment variable.

Configure the Lambda environment variable:

```text
SNS_TOPIC_ARN = your SNS topic ARN
```

The Lambda execution role needs least-privilege permissions for writing to the `MotorHealth` DynamoDB table and publishing to the configured SNS topic. The IoT Rule must be authorized to invoke the function.

### 3. Cloud resources

The project report documents the AWS configuration and architecture. The expected resources are:

- IoT Thing / certificate / IoT policy for `Motor01`
- IoT Rule `MotorHealthRule` for topic `motor/data`
- DynamoDB table `MotorHealth`
- SNS topic `MotorAlert`
- `MotorHealthProcessor` Lambda
- `MotorHealthAPI` Lambda
- API Gateway HTTP API route `GET /motor`

The API query Lambda source and complete infrastructure-as-code deployment files were not present in the supplied archive, so they are not represented as included source files.

## Security Notice

The original archive contained Wi-Fi credentials, AWS IoT device certificates, a private key, and an AWS credentials CSV. Those files and embedded secret values have deliberately **not** been copied into this repository.

If the original credentials or device certificate are still active, rotate/revoke them in the relevant services before using the project publicly. Never commit AWS access keys, private keys, certificates tied to active identities, Wi-Fi passwords, or credential CSV files. Use a dedicated least-privilege IAM identity and local secret configuration.

## Scope and Limitations

- The prototype covers one motor, `Motor01`.
- Thresholds are demonstration settings, not validated industrial protection limits.
- ADXL335 values are raw ADC readings and are not calibrated acceleration measurements.
- The digital twin is a data-backed latest-state/history representation; no 3D model, physics simulation, predictive maintenance model, or AWS IoT TwinMaker integration is implemented.
- The supplied archive includes the ESP32 sketch and telemetry-processing Lambda source. It does not include the API query Lambda source or infrastructure-as-code templates.
- The report and code describe the project implementation; this repository does not claim independent revalidation of the hardware or cloud deployment.

## Project Team

- Shah Arham Hardik (24BEC1188)
- N. V. Rithvik (24BEC1139)

**Faculty guide:** Dr. Raju Patel  
**Course:** Advanced Cloud Computing (BECE355L) · Semester 5
