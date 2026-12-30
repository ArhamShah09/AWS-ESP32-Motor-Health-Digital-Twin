import json
import boto3
from datetime import datetime, timezone

# AWS services
sns = boto3.client('sns')
dynamodb = boto3.resource('dynamodb')

# DynamoDB table
table = dynamodb.Table('MotorHealth')

# SNS topic
TOPIC_ARN = os.environ["SNS_TOPIC_ARN"]


def lambda_handler(event, context):

    print("Received event:")
    print(json.dumps(event))

    # -------------------------------------------------
    # Read values from ESP32 JSON
    # -------------------------------------------------

    motor = event.get("device", "Motor01")

    temperature = event.get("temperature", 0)

    vibration_x = event.get("vibration_x", 0)
    vibration_y = event.get("vibration_y", 0)
    vibration_z = event.get("vibration_z", 0)

    current = event.get("current", 0)

    current_raw = event.get("current_raw", 0)
    current_voltage = event.get("current_voltage", 0)

    motor_running = event.get("motor_running", True)

    fault = event.get("fault", False)

    fault_reason = event.get("fault_reason", "")

    # -------------------------------------------------
    # Timestamp
    # -------------------------------------------------

    timestamp = datetime.now(timezone.utc).isoformat()

    print("Motor:", motor)
    print("Temperature:", temperature)
    print("Current:", current)
    print("Vibration X:", vibration_x)
    print("Vibration Y:", vibration_y)
    print("Vibration Z:", vibration_z)
    print("Motor running:", motor_running)
    print("Fault:", fault)
    print("Fault reason:", fault_reason)

    # -------------------------------------------------
    # Store in DynamoDB
    # -------------------------------------------------

    table.put_item(
        Item={
            "MotorID": str(motor),
            "Timestamp": timestamp,
            "Current": str(current),
            "Temperature": str(temperature),
            "VibrationX": str(vibration_x),
            "VibrationY": str(vibration_y),
            "VibrationZ": str(vibration_z),
            "CurrentRaw": str(current_raw),
            "CurrentVoltage": str(current_voltage),
            "MotorRunning": str(motor_running),
            "Fault": str(fault),
            "FaultReason": str(fault_reason)
        }
    )

    print("Data stored in DynamoDB successfully.")

    # -------------------------------------------------
    # SNS ALERT ONLY FOR FAULT
    # -------------------------------------------------

    if event.get("fault_event", False):

        message = (
            "MOTOR HEALTH ALERT\n\n"
            f"Motor: {motor}\n"
            f"Status: {'RUNNING' if motor_running else 'STOPPED'}\n"
            f"Fault reason: {fault_reason}\n\n"
            f"Temperature: {temperature} °C\n"
            f"Current: {current} A\n"
            f"Vibration X: {vibration_x}\n"
            f"Vibration Y: {vibration_y}\n"
            f"Vibration Z: {vibration_z}\n"
        )

        sns.publish(
            TopicArn=TOPIC_ARN,
            Subject="Motor Health Alert",
            Message=message
        )

        print("SNS alert sent.")

    return {
        "statusCode": 200,
        "body": json.dumps({
            "message": "Motor data processed successfully"
        })
    }