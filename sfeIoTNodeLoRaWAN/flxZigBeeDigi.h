/*
 *---------------------------------------------------------------------------------
 *
 * Copyright (c) 2024-2026, SparkFun Electronics Inc.
 *
 * SPDX-License-Identifier: MIT
 *
 *---------------------------------------------------------------------------------
 */

#pragma once

#include "sfeNLBoard.h"

#if FLX_ZIGBEE_ENABLED

#include "flxRadioTransport.h"
#include "flxXBee3ZigBeeDriver.h"
#include <Flux/flxCoreJobs.h>
#include <Flux/flxFlux.h>
#include <string>

// Events for ZigBee TX status and RX downlink messages
flxDefineEventID(kZigBeeSendStatus);
flxDefineEventID(kZigBeeReceivedMessage);

// Default ZigBee settings
#define kDefaultZigBeePanID "0"
#define kDefaultZigBeeChannelMask "7FFF"
#define kDefaultZigBeeNodeID "IoTNode"
#define kDefaultZigBeeDestAddr "0000000000000000"

class flxZigBeeDigi : public flxActionType<flxZigBeeDigi>, public flxRadioTransport
{
  private:
    void set_isEnabled(bool bEnabled);
    bool get_isEnabled(void);

    void reset_module(void);

    void set_pan_id(std::string panID);
    std::string get_pan_id(void);
    std::string _pan_id;

    void set_channel_mask(std::string mask);
    std::string get_channel_mask(void);
    std::string _channel_mask;

    void set_node_id(std::string nodeId);
    std::string get_node_id(void);
    std::string _node_id;

    void set_network_key(std::string key);
    std::string get_network_key(void);
    std::string _network_key;

    void set_link_key(std::string key);
    std::string get_link_key(void);
    std::string _link_key;

    void set_dest_address(std::string addr);
    std::string get_dest_address(void);
    std::string _dest_address;

    void set_encryption_enabled(bool bEnabled);
    bool get_encryption_enabled(void);
    bool _encryption_enabled;

    void set_broadcast_mode(bool bBroadcast);
    bool get_broadcast_mode(void);
    bool _broadcast_mode;

    void update_system_config(void);

  public:
    flxZigBeeDigi();
    ~flxZigBeeDigi();

    // Flux properties
    flxPropertyRWBool<flxZigBeeDigi, &flxZigBeeDigi::get_isEnabled, &flxZigBeeDigi::set_isEnabled> enabled;
    flxPropertyRWString<flxZigBeeDigi, &flxZigBeeDigi::get_pan_id, &flxZigBeeDigi::set_pan_id> panID;
    flxPropertyRWString<flxZigBeeDigi, &flxZigBeeDigi::get_channel_mask, &flxZigBeeDigi::set_channel_mask>
        channelMask;
    flxPropertyRWString<flxZigBeeDigi, &flxZigBeeDigi::get_node_id, &flxZigBeeDigi::set_node_id> nodeIdentifier;
    flxPropertyRWSecureString<flxZigBeeDigi, &flxZigBeeDigi::get_network_key, &flxZigBeeDigi::set_network_key>
        networkKey;
    flxPropertyRWSecureString<flxZigBeeDigi, &flxZigBeeDigi::get_link_key, &flxZigBeeDigi::set_link_key> linkKey;
    flxPropertyRWString<flxZigBeeDigi, &flxZigBeeDigi::get_dest_address, &flxZigBeeDigi::set_dest_address>
        destAddress;
    flxPropertyRWBool<flxZigBeeDigi, &flxZigBeeDigi::get_encryption_enabled, &flxZigBeeDigi::set_encryption_enabled>
        encryptionEnabled;
    flxPropertyRWBool<flxZigBeeDigi, &flxZigBeeDigi::get_broadcast_mode, &flxZigBeeDigi::set_broadcast_mode>
        broadcastMode;

    flxPropertyHiddenBool<flxZigBeeDigi> _moduleConfigured = {false};

    // Flux input action
    flxParameterInVoid<flxZigBeeDigi, &flxZigBeeDigi::reset_module> resetModule;

    // flxRadioTransport interface
    bool connect(void) override;
    void disconnect(void) override;
    bool isConnected(void) override;

    bool initialize(void);
    void startReconnectMode(void);

    void setDelayedStartup(bool bDelay = true)
    {
        _delayedStartup = bDelay;
    }

    // Used by application transport manager to enable/disable without auto-connecting
    void setEnabledState(bool bEnabled)
    {
        _isEnabled = bEnabled;
    }

    const char *deviceAddress64(void) const
    {
        return _deviceAddr64Str;
    }

    uint8_t lastAssociationStatus(void) const
    {
        return _lastAssocStatus;
    }

    // Returns true when ZigBee and LoRaWAN share Serial1 (requiring runtime exclusivity)
    static bool sharesLoRaWANSerial(void);

    // Typed tag+value send methods (identical wire format to flxLoRaWANDigi)
    bool sendData(uint8_t tag, bool data) override;
    bool sendData(uint8_t tag, int8_t data) override;
    bool sendData(uint8_t tag, int16_t data) override;
    bool sendData(uint8_t tag, int32_t data) override;
    bool sendData(uint8_t tag, uint8_t data) override;
    bool sendData(uint8_t tag, uint16_t data) override;
    bool sendData(uint8_t tag, uint32_t data) override;
    bool sendData(uint8_t tag, float data) override;
    bool sendData(uint8_t tag, float data[2]) override;
    bool sendData(uint8_t tag, const uint8_t *data, size_t len) override;
    bool flushBuffer(void) override;

    size_t maxPayloadSize(void) const override
    {
        return kZigBeeBufferLen;
    }

    static constexpr size_t kZigBeeBufferLen = flxXBee3::kMaxRfPayload; // 84 bytes

  private:
    static void onRxCallback(const flxXBee3::RxPacket &packet, void *ctx);
    static void onTxStatusCallback(const flxXBee3::TxStatus &status, void *ctx);
    static void onModemStatusCallback(const flxXBee3::ModemStatus &status, void *ctx);

    void handleModemStatus(const flxXBee3::ModemStatus &status);

    void connectionStatusCB(void);
    bool setupModule(void);
    bool configureModule(void);
    void reconnectJobCB(void);
    void processMessagesCB(void);

    bool sendPayload(const uint8_t *payload, size_t len);
    bool checkBuffer(size_t len);

    bool _wasConnected;
    bool _isEnabled;
    bool _delayedStartup;
    bool _moduleInitialized;

    uint64_t _destAddr64Value;
    uint8_t _lastAssocStatus;

    flxJob _connectionJob;
    flxJob _reconnectJob;
    flxJob _processJob;

    flxXBee3::ISerialPort *_pSerialPort;
    flxXBee3::Driver *_pDriver;

    char _deviceAddr64Str[18];

    uint16_t _currentOffset;
    uint8_t _packetBuffer[kZigBeeBufferLen];
};

#endif // FLX_ZIGBEE_ENABLED
