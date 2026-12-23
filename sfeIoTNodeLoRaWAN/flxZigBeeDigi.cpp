/*
 *---------------------------------------------------------------------------------
 *
 * Copyright (c) 2024-2026, SparkFun Electronics Inc.
 *
 * SPDX-License-Identifier: MIT
 *
 *---------------------------------------------------------------------------------
 */

#include "flxZigBeeDigi.h"

#if FLX_ZIGBEE_ENABLED

#include <Arduino.h>
#include <Flux/flxCoreEvent.h>
#include <Flux/flxNetwork.h>
#include <Flux/flxSerial.h>
#include <Flux/flxSettings.h>
#include <lwip/def.h>
#include <string.h>

// Max join poll attempts per connect() call
static constexpr int kZigBeeMaxJoinTries = 10;
static constexpr uint32_t kZigBeeJoinPollDelayMS = 500;

// Connection monitor interval (60s)
static constexpr uint32_t kZigBeeUpdateHandlerTimeMS = 60000;

// Exponential backoff reconnect timings
static constexpr uint32_t kZigBeeReconnectInitialTime = 30000;
static constexpr uint32_t kZigBeeReconnectMaxTime = 3600000;

// Incoming frame pump interval (2s)
static constexpr uint32_t kZigBeeProcessMessagesTime = 2000;

//---------------------------------------------------------------------------------
// Arduino HardwareSerial adapter for flxXBee3::ISerialPort
//---------------------------------------------------------------------------------
class ArduinoXBeeSerialPort : public flxXBee3::ISerialPort
{
  public:
    explicit ArduinoXBeeSerialPort(HardwareSerial &serial) : _serial(serial)
    {
    }

    bool begin(uint32_t baud) override
    {
        _serial.begin(baud);
        flushRx();
        return true;
    }

    int available() override
    {
        return _serial.available();
    }

    int readByte() override
    {
        return _serial.read();
    }

    size_t writeBytes(const uint8_t *data, size_t len) override
    {
        size_t written = _serial.write(data, len);
        _serial.flush();
        return written;
    }

    void flushRx() override
    {
        while (_serial.available() > 0)
            _serial.read();
    }

    uint32_t millisNow() override
    {
        return millis();
    }

    void delayMs(uint32_t ms) override
    {
        delay(ms);
    }

  private:
    HardwareSerial &_serial;
};

//---------------------------------------------------------------------------------
// Static callbacks from flxXBee3::Driver
//---------------------------------------------------------------------------------
void flxZigBeeDigi::onRxCallback(const flxXBee3::RxPacket &packet, void *ctx)
{
    (void)ctx;

    // Compatible with LoRaWAN downlink LED commands (1..4 byte payloads)
    if (packet.payloadSize > 0 && packet.payloadSize <= 4)
    {
        uint32_t message = 0;
        memcpy(&message, packet.payload, packet.payloadSize);
        flxSendEvent(flxEvent::kZigBeeReceivedMessage, message);
    }

    if (flxIsLoggingVerbose() && packet.payloadSize > 0)
    {
        char srcAddr[18];
        flxXBee3::formatAddr64(packet.srcAddr64, srcAddr, sizeof(srcAddr));
        flxLog_V_(F("[ZigBee] Received Packet from %s (0x%04X): {"), srcAddr, packet.srcAddr16);
        for (uint16_t i = 0; i < packet.payloadSize; i++)
            flxLog_N_(F("0x%02X "), packet.payload[i]);
        flxLog_N(F("} Opts: 0x%02X"), packet.rxOptions);
    }
}

void flxZigBeeDigi::onTxStatusCallback(const flxXBee3::TxStatus &status, void *ctx)
{
    (void)ctx;

    const bool ok = (status.deliveryStatus == flxXBee3::kDeliverySuccess);
    flxSendEvent(flxEvent::kZigBeeSendStatus, ok);

    if (flxIsLoggingVerbose())
    {
        if (ok)
        {
            flxLog_N_("[");
            flxSerial.textToGreen();
            flxLog_N_(F("sent"));
            flxSerial.textToNormal();
            flxLog_N(F("] Frame ID: 0x%02X Dest16: 0x%04X Retries: %u"), status.frameId, status.destAddr16,
                     status.retryCount);
        }
        else
        {
            flxLog_N_("[");
            flxSerial.textToRed();
            flxLog_N_(F("failed"));
            flxSerial.textToNormal();
            flxLog_N(F("] Frame ID: 0x%02X Reason: %s (0x%02X)"), status.frameId,
                     flxXBee3::deliveryStatusToString(status.deliveryStatus), status.deliveryStatus);
        }
    }
}

void flxZigBeeDigi::onModemStatusCallback(const flxXBee3::ModemStatus &status, void *ctx)
{
    if (ctx)
        static_cast<flxZigBeeDigi *>(ctx)->handleModemStatus(status);
}

void flxZigBeeDigi::handleModemStatus(const flxXBee3::ModemStatus &status)
{
    if (status.status == flxXBee3::kModemDisassociated)
    {
        _lastAssocStatus = 0xFF;
        if (_wasConnected)
        {
            _wasConnected = false;
            flxSendEvent(flxEvent::kOnConnectionChange, false);
            flxLog_W(F("[ZigBee] Disassociated from network - entering reconnect mode"));
            flxRemoveJobFromQueue(_connectionJob);
            flxRemoveJobFromQueue(_processJob);
            startReconnectMode();
        }
    }
    else if (status.status == flxXBee3::kModemJoinedNetwork)
    {
        _lastAssocStatus = flxXBee3::kAssocJoined;
        if (!_wasConnected)
        {
            _wasConnected = true;
            flxSendEvent(flxEvent::kOnConnectionChange, true);
        }
    }
}

//---------------------------------------------------------------------------------
// Constructor / Destructor
//---------------------------------------------------------------------------------
flxZigBeeDigi::flxZigBeeDigi()
    : _pan_id{kDefaultZigBeePanID}, _channel_mask{kDefaultZigBeeChannelMask}, _node_id{kDefaultZigBeeNodeID},
      _network_key{""}, _link_key{""}, _dest_address{kDefaultZigBeeDestAddr}, _encryption_enabled{true},
      _broadcast_mode{false}, _wasConnected{false}, _isEnabled{false}, _delayedStartup{false},
      _moduleInitialized{false}, _destAddr64Value{flxXBee3::kCoordAddr64}, _lastAssocStatus{0xFF},
      _pSerialPort{nullptr}, _pDriver{nullptr}, _deviceAddr64Str{'\0'}, _currentOffset{0}
{
    memset(_packetBuffer, 0, sizeof(_packetBuffer));
    setName("ZigBee Network", "Digi XBee3 ZigBee 3.0 connection for the system");
    flux_add(this);
}

flxZigBeeDigi::~flxZigBeeDigi()
{
    disconnect();
    if (_pDriver)
    {
        delete _pDriver;
        _pDriver = nullptr;
    }
    if (_pSerialPort)
    {
        delete _pSerialPort;
        _pSerialPort = nullptr;
    }
}

bool flxZigBeeDigi::sharesLoRaWANSerial(void)
{
    return static_cast<const void *>(&FLX_ZIGBEE_SERIAL) == static_cast<const void *>(&Serial1);
}

//---------------------------------------------------------------------------------
// Property getters / setters
//---------------------------------------------------------------------------------
void flxZigBeeDigi::set_isEnabled(bool bEnabled)
{
    if (_isEnabled == bEnabled)
        return;

    _isEnabled = bEnabled;

    if (_isEnabled)
    {
        if (!connect())
            startReconnectMode();
    }
    else
    {
        disconnect();
    }
}

bool flxZigBeeDigi::get_isEnabled(void)
{
    return _isEnabled;
}

void flxZigBeeDigi::update_system_config(void)
{
    if (_pDriver == nullptr)
        return;

    _moduleConfigured = false;
    flxSettings.save(this, true);
    flxSendEvent(flxEvent::kSystemNeedsRestart);
}

void flxZigBeeDigi::set_pan_id(std::string panID)
{
    _pan_id = panID;
    update_system_config();
}

std::string flxZigBeeDigi::get_pan_id(void)
{
    return _pan_id;
}

void flxZigBeeDigi::set_channel_mask(std::string mask)
{
    _channel_mask = mask;
    update_system_config();
}

std::string flxZigBeeDigi::get_channel_mask(void)
{
    return _channel_mask;
}

void flxZigBeeDigi::set_node_id(std::string nodeId)
{
    if (nodeId.size() > 20)
        nodeId.resize(20);
    _node_id = nodeId;
    update_system_config();
}

std::string flxZigBeeDigi::get_node_id(void)
{
    return _node_id;
}

void flxZigBeeDigi::set_network_key(std::string key)
{
    _network_key = key;
    update_system_config();
}

std::string flxZigBeeDigi::get_network_key(void)
{
    return _network_key;
}

void flxZigBeeDigi::set_link_key(std::string key)
{
    _link_key = key;
    update_system_config();
}

std::string flxZigBeeDigi::get_link_key(void)
{
    return _link_key;
}

void flxZigBeeDigi::set_dest_address(std::string addr)
{
    uint64_t parsed = flxXBee3::kCoordAddr64;
    if (flxXBee3::parseHexUInt64(addr.c_str(), parsed))
    {
        _destAddr64Value = parsed;
        _dest_address = addr;
    }
    else
    {
        flxLog_W(F("[ZigBee] Invalid 64-bit destination address `%s` (expected hex, e.g. 0000000000000000)"),
                 addr.c_str());
    }
}

std::string flxZigBeeDigi::get_dest_address(void)
{
    return _dest_address;
}

void flxZigBeeDigi::set_encryption_enabled(bool bEnabled)
{
    if (_encryption_enabled == bEnabled)
        return;
    _encryption_enabled = bEnabled;
    update_system_config();
}

bool flxZigBeeDigi::get_encryption_enabled(void)
{
    return _encryption_enabled;
}

void flxZigBeeDigi::set_broadcast_mode(bool bBroadcast)
{
    _broadcast_mode = bBroadcast;
}

bool flxZigBeeDigi::get_broadcast_mode(void)
{
    return _broadcast_mode;
}

//---------------------------------------------------------------------------------
// Module Configuration (persistent AT parameters on XBee3)
//---------------------------------------------------------------------------------
bool flxZigBeeDigi::configureModule(void)
{
    if (!_isEnabled || _pDriver == nullptr)
        return false;

    // ZigBee Stack Profile: ZS = 2 (ZigBee-PRO / ZigBee 3.0)
    uint8_t zs = 0x02;
    if (!_pDriver->sendAtCommand("ZS", &zs, 1))
        flxLog_D(F("%s: Failed to set ZigBee stack profile (ZS=2)"), name());
    flxLog_N_(F("."));

    // Channel Verification: JV = 1 (verify coordinator on startup/rejoin)
    uint8_t jv = 0x01;
    if (!_pDriver->sendAtCommand("JV", &jv, 1))
        flxLog_D(F("%s: Failed to set Channel Verification (JV=1)"), name());
    flxLog_N_(F("."));

    // Extended PAN ID (ID)
    if (!_pan_id.empty())
    {
        uint8_t panBytes[8];
        int panLen = flxXBee3::parseHexString(_pan_id.c_str(), panBytes, sizeof(panBytes));
        if (panLen > 0)
        {
            flxLog_N_("Setting PAN ID: %s [", _pan_id.c_str());
            if (_pDriver->sendAtCommand("ID", panBytes, static_cast<uint8_t>(panLen)))
            {
                flxSerial.textToGreen();
                flxLog_N_(F("ok"));
            }
            else
            {
                flxSerial.textToYellow();
                flxLog_N_(F("failed"));
            }
            flxSerial.textToNormal();
            flxLog_N_(F("] "));
        }
    }
    flxLog_N_(F("."));

    // Scan Channels Mask (SC)
    if (!_channel_mask.empty())
    {
        uint16_t maskVal = 0x7FFF;
        if (flxXBee3::parseHexUInt16(_channel_mask.c_str(), maskVal))
        {
            uint8_t scBytes[2] = {static_cast<uint8_t>((maskVal >> 8) & 0xFF), static_cast<uint8_t>(maskVal & 0xFF)};
            if (!_pDriver->sendAtCommand("SC", scBytes, sizeof(scBytes)))
                flxLog_W(F("%s: Failed to set Channel Mask (SC=%s)"), name(), _channel_mask.c_str());
        }
    }
    flxLog_N_(F("."));

    // Node Identifier (NI)
    if (!_node_id.empty())
    {
        uint8_t niLen = static_cast<uint8_t>(_node_id.size() > 20 ? 20 : _node_id.size());
        if (!_pDriver->sendAtCommand("NI", reinterpret_cast<const uint8_t *>(_node_id.c_str()), niLen))
            flxLog_W(F("%s: Failed to set Node Identifier (NI)"), name());
    }
    flxLog_N_(F("."));

    // Encryption Enable (EE) & Encryption Options (EO = 0x02 for ZigBee 3.0 Trust Center)
    uint8_t ee = _encryption_enabled ? 0x01 : 0x00;
    if (!_pDriver->sendAtCommand("EE", &ee, 1))
        flxLog_W(F("%s: Failed to set Encryption Enable (EE=%u)"), name(), ee);

    if (_encryption_enabled)
    {
        uint8_t eo = 0x02;
        (void)_pDriver->sendAtCommand("EO", &eo, 1);

        // Link Key (KY) - optional 128-bit hex; if empty, XBee3 uses standard ZigBee 3.0 TC link key
        if (!_link_key.empty())
        {
            uint8_t keyBytes[16];
            int keyLen = flxXBee3::parseHexString(_link_key.c_str(), keyBytes, sizeof(keyBytes));
            if (keyLen > 0)
            {
                flxLog_N_(F(". setting Link Key ["));
                if (_pDriver->sendAtCommand("KY", keyBytes, static_cast<uint8_t>(keyLen)))
                {
                    flxSerial.textToGreen();
                    flxLog_N_(F("ok"));
                }
                else
                {
                    flxSerial.textToYellow();
                    flxLog_N_(F("failed"));
                }
                flxSerial.textToNormal();
                flxLog_N_(F("] "));
            }
            else
            {
                flxLog_W(F("%s: Invalid Link Key hex format"), name());
            }
        }

        // Network Key (NK) - optional 128-bit hex
        if (!_network_key.empty())
        {
            uint8_t keyBytes[16];
            int keyLen = flxXBee3::parseHexString(_network_key.c_str(), keyBytes, sizeof(keyBytes));
            if (keyLen > 0)
            {
                flxLog_N_(F(". setting Network Key ["));
                if (_pDriver->sendAtCommand("NK", keyBytes, static_cast<uint8_t>(keyLen)))
                {
                    flxSerial.textToGreen();
                    flxLog_N_(F("ok"));
                }
                else
                {
                    flxSerial.textToYellow();
                    flxLog_N_(F("failed"));
                }
                flxSerial.textToNormal();
                flxLog_N_(F("] "));
            }
            else
            {
                flxLog_W(F("%s: Invalid Network Key hex format"), name());
            }
        }
    }
    flxLog_N_(F("."));

    // Standard API RX frames (AO = 0x00 -> emits 0x90 Receive Packet)
    uint8_t ao = 0x00;
    if (!_pDriver->sendAtCommand("AO", &ao, 1))
        flxLog_D(F("%s: Failed to set API Options (AO=0)"), name());

    // Persist and apply changes
    if (!_pDriver->writeConfig())
        flxLog_D(F("%s: Failed to write ZigBee module configuration (WR)"), name());
    flxLog_N_(F("."));

    if (!_pDriver->applyChanges())
        flxLog_D(F("%s: Failed to apply ZigBee module configuration (AC)"), name());
    flxLog_N_(F("."));

    return true;
}

//---------------------------------------------------------------------------------
// Module Initialization
//---------------------------------------------------------------------------------
bool flxZigBeeDigi::setupModule(void)
{
    if (!_pSerialPort)
    {
        _pSerialPort = new ArduinoXBeeSerialPort(FLX_ZIGBEE_SERIAL);
        if (!_pSerialPort)
        {
            flxLog_E(F("%s: Failed to allocate ZigBee serial adapter"), name());
            return false;
        }
    }

    if (!_pDriver)
    {
        _pDriver = new flxXBee3::Driver(_pSerialPort);
        if (!_pDriver)
        {
            flxLog_E(F("%s: Failed to create XBee3 ZigBee driver"), name());
            return false;
        }
        _pDriver->setCallbacks(onRxCallback, onTxStatusCallback, onModemStatusCallback, this);
    }

    if (!_pDriver->begin(FLX_ZIGBEE_BAUD))
    {
        flxLog_E_(F("%s: Failed to initialize ZigBee UART"), name());
        return false;
    }

    // Parse destination address cache
    uint64_t parsedDest = flxXBee3::kCoordAddr64;
    if (flxXBee3::parseHexUInt64(_dest_address.c_str(), parsedDest))
        _destAddr64Value = parsedDest;

    // Query IEEE 64-bit address (SH + SL) to confirm XBee3 is responsive in API Mode 1
    uint64_t addr64 = 0;
    bool gotAddr = false;
    for (int i = 0; i < 3; i++)
    {
        flxLog_N_(F("."));
        if (_pDriver->readIeeeAddress(addr64))
        {
            gotAddr = true;
            break;
        }
        delay(100);
    }

    if (!gotAddr)
    {
        flxLog_E_(F("%s: XBee3 ZigBee module not responding in API Mode 1"), name());
        return false;
    }

    flxXBee3::formatAddr64(addr64, _deviceAddr64Str, sizeof(_deviceAddr64Str));
    flxLog_V_(F("ZigBee IEEE Addr: %s "), _deviceAddr64Str);

    if (_moduleConfigured() == false)
    {
        if (!configureModule())
            return false;
        _moduleConfigured = true;
        flxSettings.save(this, true);
    }

    _moduleInitialized = true;
    return true;
}

//---------------------------------------------------------------------------------
// Connection Management
//---------------------------------------------------------------------------------
bool flxZigBeeDigi::connect(void)
{
    if (!_isEnabled)
        return false;

    if (isConnected())
        return true;

    flxLog_I_(F(" Connecting to ZigBee network."));

    if (!_moduleInitialized)
    {
        if (!setupModule())
        {
            flxSerial.textToRed();
            flxLog_N(F("Failed!"));
            flxSerial.textToNormal();
            return false;
        }
    }

    // Poll Association Indication (AT AI) until 0x00 (joined)
    bool joined = false;
    for (int i = 0; i < kZigBeeMaxJoinTries; i++)
    {
        flxLog_N_(F("."));
        uint8_t ai = 0xFF;
        if (_pDriver->getAssociationStatus(ai))
        {
            _lastAssocStatus = ai;
            if (ai == flxXBee3::kAssocJoined)
            {
                joined = true;
                break;
            }
        }
        delay(kZigBeeJoinPollDelayMS);
    }

    if (!joined)
    {
        flxSerial.textToRed();
        flxLog_N(F("Failed! (%s, AI=0x%02X)"), flxXBee3::associationStatusToString(_lastAssocStatus), _lastAssocStatus);
        flxSerial.textToNormal();
        return false;
    }

    flxSerial.textToGreen();
    flxLog_N(F("Joined!"));
    flxSerial.textToNormal();

    _wasConnected = true;
    flxSendEvent(flxEvent::kOnConnectionChange, true);

    _connectionJob.setPeriod(kZigBeeUpdateHandlerTimeMS);
    flxAddJobToQueue(_connectionJob);
    flxAddJobToQueue(_processJob);

    return true;
}

void flxZigBeeDigi::disconnect(void)
{
    flxRemoveJobFromQueue(_connectionJob);
    flxRemoveJobFromQueue(_reconnectJob);
    flxRemoveJobFromQueue(_processJob);

    if (_pDriver && _wasConnected)
        (void)_pDriver->networkReset();

    if (_wasConnected)
        flxSendEvent(flxEvent::kOnConnectionChange, false);

    _wasConnected = false;
    _lastAssocStatus = 0xFF;
    _currentOffset = 0;
    memset(_packetBuffer, 0, sizeof(_packetBuffer));
}

bool flxZigBeeDigi::isConnected(void)
{
    return _isEnabled && _pDriver != nullptr && _wasConnected;
}

bool flxZigBeeDigi::initialize(void)
{
    flxRegister(enabled, "Enabled", "Enable or Disable the ZigBee Network connection");
    flxRegister(panID, "PAN ID", "Extended ZigBee PAN ID in hex (0 = join any)");
    flxRegister(channelMask, "Channel Mask", "16-bit ZigBee channel scan mask in hex (default 7FFF)");
    flxRegister(nodeIdentifier, "Node Identifier", "Human-readable XBee3 Node Identifier (NI)");
    flxRegister(networkKey, "Network Key", "128-bit ZigBee Network Key (NK, 32 hex chars, optional)");
    flxRegister(linkKey, "Link Key", "128-bit ZigBee Link Key (KY, 32 hex chars, optional)");
    flxRegister(destAddress, "Destination Address", "64-bit destination address in hex (0 = Coordinator)");
    flxRegister(encryptionEnabled, "Encryption Enabled", "Enable ZigBee 3.0 AES-128 encryption (EE)");
    flxRegister(broadcastMode, "Broadcast Mode", "Send telemetry as broadcast instead of unicast");

    flxRegister(_moduleConfigured, "zb-mod-config");
    flxRegister(resetModule, "Reset", "Reset and reconfigure the ZigBee module");

    _connectionJob.setup("Digi ZigBee Connection", kZigBeeUpdateHandlerTimeMS, this, &flxZigBeeDigi::connectionStatusCB);
    _reconnectJob.setup("Digi ZigBee Reconnect", kZigBeeReconnectInitialTime, this, &flxZigBeeDigi::reconnectJobCB);
    _processJob.setup("ZigBee Process", kZigBeeProcessMessagesTime, this, &flxZigBeeDigi::processMessagesCB);

    if (_delayedStartup)
    {
        _delayedStartup = false;
        return true;
    }

    if (!_isEnabled)
        return true;

    return connect();
}

void flxZigBeeDigi::reset_module(void)
{
    flxLog_I_(F("Resetting the ZigBee module.."));

    _moduleConfigured = false;
    flxSettings.save(this, true);

    disconnect();
    if (_pDriver)
        (void)_pDriver->softwareReset();
    _moduleInitialized = false;

    if (!setupModule())
    {
        flxSerial.textToRed();
        flxLog_N(F("failed"));
        flxSerial.textToNormal();
        return;
    }

    flxSerial.textToGreen();
    flxLog_N(F("success"));
    flxSerial.textToNormal();

    if (_isEnabled)
        connect();
}

//---------------------------------------------------------------------------------
// Jobs (Connection monitor, Reconnect backoff, Incoming message pump)
//---------------------------------------------------------------------------------
void flxZigBeeDigi::connectionStatusCB(void)
{
    if (!_isEnabled || _pDriver == nullptr)
        return;

    uint8_t ai = 0xFF;
    bool isConn = _pDriver->getAssociationStatus(ai) && (ai == flxXBee3::kAssocJoined);
    _lastAssocStatus = ai;

    if (isConn != _wasConnected)
    {
        _wasConnected = isConn;
        flxSendEvent(flxEvent::kOnConnectionChange, _wasConnected);
    }

    if (!_wasConnected)
    {
        flxRemoveJobFromQueue(_connectionJob);
        flxRemoveJobFromQueue(_processJob);
        startReconnectMode();
    }
}

void flxZigBeeDigi::processMessagesCB(void)
{
    if (!_isEnabled || _pDriver == nullptr)
        return;

    _pDriver->process();
}

void flxZigBeeDigi::reconnectJobCB(void)
{
    if (!_isEnabled)
    {
        flxRemoveJobFromQueue(_reconnectJob);
        return;
    }

    if (isConnected() || connect())
    {
        flxRemoveJobFromQueue(_reconnectJob);
        return;
    }

    uint32_t currentPeriod = _reconnectJob.period();
    if (currentPeriod < kZigBeeReconnectMaxTime)
    {
        currentPeriod *= 2;
        if (currentPeriod > kZigBeeReconnectMaxTime)
            currentPeriod = kZigBeeReconnectMaxTime;
        _reconnectJob.setPeriod(currentPeriod);
        flxUpdateJobInQueue(_reconnectJob);
    }
}

void flxZigBeeDigi::startReconnectMode(void)
{
    if (_isEnabled)
    {
        _reconnectJob.setPeriod(kZigBeeReconnectInitialTime);
        flxAddJobToQueue(_reconnectJob);
    }
}

//---------------------------------------------------------------------------------
// Payload Packing & Transmission (tag + big-endian value, 84-byte ZigBee buffer)
//---------------------------------------------------------------------------------
bool flxZigBeeDigi::sendPayload(const uint8_t *payload, size_t len)
{
    if (payload == nullptr || len == 0 || len > kZigBeeBufferLen || _pDriver == nullptr)
        return false;

    if (!isConnected())
        return false;

    const uint64_t targetAddr = _broadcast_mode ? flxXBee3::kBroadcastAddr64 : _destAddr64Value;

    if (flxIsLoggingVerbose())
    {
        char destStr[18];
        flxXBee3::formatAddr64(targetAddr, destStr, sizeof(destStr));
        flxLog_V_(F("[%s] Sending packet (%uB -> %s): 0x"), name(), static_cast<unsigned>(len), destStr);
        for (size_t i = 0; i < len; i++)
            flxLog_N_(F("%02X"), payload[i]);
        flxLog_N_(" - ");
    }

    uint8_t frameId = 0;
    bool sent = _pDriver->sendTxRequest(targetAddr, payload, static_cast<uint16_t>(len), &frameId);
    if (sent)
    {
        // Process immediate TX status response if already available
        _pDriver->process();
    }
    return sent;
}

bool flxZigBeeDigi::checkBuffer(size_t len)
{
    if (!_isEnabled || _pDriver == nullptr || len == 0 || !isConnected())
        return false;

    if (len > kZigBeeBufferLen)
    {
        flxLog_E(F("ZigBee: Buffer overflow. Data size (%u) > packet size (%u)"), static_cast<unsigned>(len),
                 static_cast<unsigned>(kZigBeeBufferLen));
        return false;
    }

    if (_currentOffset + len > kZigBeeBufferLen)
    {
        if (!sendPayload(_packetBuffer, _currentOffset))
            flxLog_W(F("[%s] Error sending ZigBee packet"), name());
        _currentOffset = 0;
        memset(_packetBuffer, 0, sizeof(_packetBuffer));
    }

    return true;
}

bool flxZigBeeDigi::sendData(uint8_t tag, bool data)
{
    uint8_t tmp = data ? 1 : 0;
    return sendData(tag, tmp);
}

bool flxZigBeeDigi::sendData(uint8_t tag, uint8_t data)
{
    return sendData(tag, &data, sizeof(data));
}

bool flxZigBeeDigi::sendData(uint8_t tag, int8_t data)
{
    uint8_t raw = static_cast<uint8_t>(data);
    return sendData(tag, raw);
}

bool flxZigBeeDigi::sendData(uint8_t tag, uint16_t data)
{
    uint16_t data16 = htons(data);
    return sendData(tag, reinterpret_cast<const uint8_t *>(&data16), sizeof(data16));
}

bool flxZigBeeDigi::sendData(uint8_t tag, int16_t data)
{
    uint16_t raw = static_cast<uint16_t>(data);
    return sendData(tag, raw);
}

bool flxZigBeeDigi::sendData(uint8_t tag, uint32_t data)
{
    uint32_t data32 = htonl(data);
    return sendData(tag, reinterpret_cast<const uint8_t *>(&data32), sizeof(data32));
}

bool flxZigBeeDigi::sendData(uint8_t tag, int32_t data)
{
    uint32_t raw = static_cast<uint32_t>(data);
    return sendData(tag, raw);
}

bool flxZigBeeDigi::sendData(uint8_t tag, float data)
{
    uint32_t raw = 0;
    memcpy(&raw, &data, sizeof(raw));
    return sendData(tag, raw);
}

bool flxZigBeeDigi::sendData(uint8_t tag, float data[2])
{
    uint32_t raw0 = 0;
    uint32_t raw1 = 0;
    memcpy(&raw0, &data[0], sizeof(raw0));
    memcpy(&raw1, &data[1], sizeof(raw1));

    uint32_t data32[2] = {htonl(raw0), htonl(raw1)};
    return sendData(tag, reinterpret_cast<const uint8_t *>(data32), sizeof(data32));
}

bool flxZigBeeDigi::sendData(uint8_t tag, const uint8_t *data, size_t len)
{
    if (!checkBuffer(len + 1))
        return false;

    _packetBuffer[_currentOffset++] = tag;
    memcpy(_packetBuffer + _currentOffset, data, len);

    if (flxIsLoggingVerbose())
    {
        flxLog_N_(F("0x"));
        for (size_t i = 0; i < len; i++)
            flxLog_N_(F("%02X"), data[i]);
        flxLog_N(F(""));
    }

    _currentOffset += static_cast<uint16_t>(len);
    return true;
}

bool flxZigBeeDigi::flushBuffer(void)
{
    if (_currentOffset == 0)
        return true;

    bool status = sendPayload(_packetBuffer, _currentOffset);
    _currentOffset = 0;
    memset(_packetBuffer, 0, sizeof(_packetBuffer));
    return status;
}

#endif // FLX_ZIGBEE_ENABLED
