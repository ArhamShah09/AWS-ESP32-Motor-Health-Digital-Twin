// Copy this file to secrets.h and fill in your own values.
// NEVER commit secrets.h, private keys, device certificates, or Wi-Fi passwords.

#pragma once

const char* WIFI_SSID = "YOUR_WIFI_SSID";
const char* WIFI_PASSWORD = "YOUR_WIFI_PASSWORD";
const char* AWS_IOT_ENDPOINT = "YOUR_AWS_IOT_ENDPOINT";

// Paste the Amazon Root CA certificate, active device certificate,
// and matching private key only into your local secrets.h file.
const char* ROOT_CA = R"EOF(
PASTE_AMAZON_ROOT_CA_CERTIFICATE_HERE
)EOF";

const char* DEVICE_CERTIFICATE = R"EOF(
PASTE_DEVICE_CERTIFICATE_HERE
)EOF";

const char* PRIVATE_KEY = R"EOF(
PASTE_DEVICE_PRIVATE_KEY_HERE
)EOF";
