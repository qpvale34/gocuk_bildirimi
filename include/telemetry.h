#ifndef TELEMETRY_H
#define TELEMETRY_H

#include <Arduino.h>
#include <WiFi.h>
#include "config.h"
#include "types.h"
#include "state_machine.h"
#include "sensor_analysis.h"
#include "error_handler.h"
#include "debug.h"

// External declarations for variables defined in main.cpp
extern SensorReading currentReading;
extern SystemStatus sysStatus;
extern EarthquakeAnalysis eqAnalysis;
extern const char* uiStateToString();

// =============================================================================
// TelemetryPacket - Structured data packet for serial transmission
// =============================================================================

struct TelemetryPacket {
  unsigned long timestamp;      // millis() timestamp
  float weight;              // Weight in kg (clamped to 0 if negative)
  double latitude;            // Latitude (0.0 if invalid)
  double longitude;           // Longitude (0.0 if invalid)
  bool gpsValid;             // GPS valid flag
  bool wifiConnected;        // WiFi connected flag
  const char* systemState;     // System state string
  uint8_t earthquakeState;    // Earthquake state (0-3)
  float amplitude;            // Seismograph amplitude
  float frequency;            // Seismograph frequency (Hz)
  uint8_t checksum;           // XOR checksum of all data bytes
  
  // Default constructor
  TelemetryPacket() : timestamp(0), weight(0.0f), latitude(0.0), longitude(0.0),
                       gpsValid(false), wifiConnected(false), systemState("UNKNOWN"),
                       earthquakeState(0), amplitude(0.0f), frequency(0.0f), checksum(0) {}
};

// =============================================================================
// TelemetryManager - Handles 3-second telemetry broadcast
// =============================================================================

class TelemetryManager {
private:
  NonBlockingTimer telemetryTimer;  // 3000ms (3-second) interval timer
  char buffer[256];               // Transmission buffer
  float currentAmplitude;         // Current amplitude value
  float currentFrequency;         // Current frequency value
  
  // Calculate XOR checksum of data buffer
  uint8_t calculateChecksum(const char* data, size_t len) {
    uint8_t crc = 0;
    for (size_t i = 0; i < len; i++) {
      crc ^= (uint8_t)data[i];
    }
    return crc;
  }
  
  // Check if serial TX buffer has enough space
  bool canTransmit(size_t dataLen) {
    // Serial.availableForWrite() returns space in TX buffer
    // Default TX buffer is 128 bytes, we increased to 256
    int available = Serial.availableForWrite();
    return (available >= (int)dataLen);
  }
  
  // Collect data from system state (data acquisition layer)
  void collectData(TelemetryPacket& pkt) {
    // 1. Timestamp
    pkt.timestamp = millis();
    
    // 2. Weight (already clamped in StateMachine::setWeight(), but double-check)
    if (currentReading.weightValid) {
      pkt.weight = currentReading.weight;
      if (pkt.weight < 0.0f) pkt.weight = 0.0f;  // Clamp negative to 0
    } else {
      pkt.weight = 0.0f;
    }
    
    // 3. GPS coordinates
    if (currentReading.gpsValid) {
      pkt.latitude = currentReading.latitude;
      pkt.longitude = currentReading.longitude;
      pkt.gpsValid = true;
    } else {
      pkt.latitude = 0.0;
      pkt.longitude = 0.0;
      pkt.gpsValid = false;
    }
    
    // 4. WiFi status
    pkt.wifiConnected = (sysStatus.isWiFiConnected || WiFi.status() == WL_CONNECTED);
    
    // 5. System state (from state machine)
    pkt.systemState = uiStateToString();  // Already defined in main.cpp
    
    // 6. Earthquake state
    pkt.earthquakeState = (uint8_t)eqAnalysis.state;
    
    // 7. Amplitude and frequency
    // Varsayılan olarak en güncel waveform parametrelerini kullan.
    pkt.amplitude = currentAmplitude;
    pkt.frequency = currentFrequency;

    // Harici güncelleme yoksa ağırlık oranından güvenli aralıkta türet.
    if (pkt.amplitude <= 0.0f || pkt.frequency <= 0.0f) {
      float thresholdKg = SensorConfig::WEIGHT_THRESHOLD_KG;
      if (pkt.weight > 0.0f && thresholdKg > 0.0f) {
        float ratio = pkt.weight / thresholdKg;
        if (ratio < 0.0f) ratio = 0.0f;
        if (ratio > 1.0f) ratio = 1.0f;
        pkt.amplitude = 25.0f + (ratio * 75.0f);   // 25 to 100
        pkt.frequency = 0.5f + (ratio * 5.0f);     // 0.5 to 5.5 Hz
      } else {
        pkt.amplitude = 25.0f;
        pkt.frequency = 0.5f;
      }
    }
  }
  
  // Format packet as JSON (processing layer)
  // Returns length of formatted data, or -1 on error
  int formatPacket(const TelemetryPacket& pkt) {
    // JSON format:
    // {"ts":123456,"w":12.34,"lat":41.012345,"lon":28.987654,"gps":1,"wf":1,"st":"IDLE","eq":0,"amp":25.5,"freq":1.2,"crc":123}\n
    
    int len = snprintf(buffer, sizeof(buffer),
      "{\"ts\":%lu,\"w\":%.2f,\"lat\":%.6f,\"lon\":%.6f,\"gps\":%d,\"wf\":%d,\"st\":\"%s\",\"eq\":%d,\"amp\":%.1f,\"freq\":%.1f,",
      pkt.timestamp,
      pkt.weight,
      pkt.latitude, pkt.longitude,
      pkt.gpsValid ? 1 : 0,
      pkt.wifiConnected ? 1 : 0,
      pkt.systemState,
      (int)pkt.earthquakeState,
      pkt.amplitude,
      pkt.frequency
    );
    
    // Check for buffer overflow
    if (len < 0 || len >= (int)sizeof(buffer)) {
      return -1;  // Buffer overflow
    }
    
    // Calculate and append checksum
    uint8_t crc = calculateChecksum(buffer, len);
    int crcLen = snprintf(buffer + len, sizeof(buffer) - len, "\"crc\":%d}\n", crc);
    
    if (crcLen < 0 || (len + crcLen) >= (int)sizeof(buffer)) {
      return -1;  // Buffer overflow
    }
    
    return len + crcLen;  // Total length
  }
  
  // Transmit packet via serial (transmission layer)
  // Returns true if transmitted successfully
  bool transmitPacket(int dataLen) {
    if (dataLen <= 0) return false;
    
    // Non-blocking check: is TX buffer ready?
    if (!canTransmit(dataLen)) {
      // Buffer full, skip this transmission
      DEBUG_PRINTLN("[TELEMETRY] Serial buffer full, skipping");
      return false;
    }
    
    // Write data to serial (non-blocking if buffer has space)
    size_t written = Serial.write((uint8_t*)buffer, dataLen);
    
    if (written != (size_t)dataLen) {
      DEBUG_PRINTLN("[TELEMETRY] Write failed");
      return false;
    }
    
    // Flush to ensure transmission (optional, can be blocking)
    // Serial.flush();  // Commented out to avoid blocking
    
    return true;
  }

public:
  // Constructor: 3-second (3000ms) interval
  TelemetryManager() : telemetryTimer(TELEMETRY_INTERVAL_MS),
                         currentAmplitude(25.0f), currentFrequency(0.5f) {}
  
  // Initialize telemetry system
  void begin(long baudRate = TELEMETRY_BAUD_RATE) {
    // Note: Serial.begin() is already called in main.cpp setup()
    // We just need to log that telemetry is ready
    DEBUG_PRINTLN("Telemetry system initialized");
    DEBUG_PRINT("Baud rate: ");
    DEBUG_PRINTLN(baudRate);
    DEBUG_PRINT("Interval: ");
    DEBUG_PRINT(TELEMETRY_INTERVAL_MS);
    DEBUG_PRINTLN(" ms (3 seconds)");
  }
  
  // Check if it's time to broadcast
  bool shouldBroadcast() {
    return telemetryTimer.shouldRun();
  }
  
  // Main broadcast function (calls all layers)
  bool broadcast() {
    TelemetryPacket pkt;
    
    // Layer 1: Data Acquisition
    collectData(pkt);
    
    // Layer 2: Processing (format as JSON)
    int dataLen = formatPacket(pkt);
    if (dataLen < 0) {
      DEBUG_PRINTLN("[TELEMETRY] Packet formatting failed (buffer overflow?)");
      return false;
    }
    
    // Layer 3: Transmission
    bool success = transmitPacket(dataLen);
    
    if (success) {
      DEBUG_PRINT("[TELEMETRY] Sent: ");
      DEBUG_PRINTLN(buffer);
    }
    
    return success;
  }
  
  // Update amplitude/frequency if calculated elsewhere
  void updateWaveformParams(float amp, float freq) {
    if (amp < 25.0f) amp = 25.0f;
    if (amp > 100.0f) amp = 100.0f;
    if (freq < 0.5f) freq = 0.5f;
    if (freq > 5.5f) freq = 5.5f;
    currentAmplitude = amp;
    currentFrequency = freq;
  }
};

#endif // TELEMETRY_H
