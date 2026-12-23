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

#include <stddef.h>
#include <stdint.h>

namespace flxXBee3
{

static constexpr uint8_t kStartDelimiter = 0x7E;
static constexpr uint16_t kMaxFrameData = 256;
static constexpr uint16_t kMaxRfPayload = 84; // Safe max for ZigBee 3.0 with encryption (EE=1)

static constexpr uint64_t kCoordAddr64 = 0x0000000000000000ULL;
static constexpr uint64_t kBroadcastAddr64 = 0x000000000000FFFFULL;
static constexpr uint16_t kUnknownAddr16 = 0xFFFE;

// Digi XBee3 ZigBee API Mode 1 Frame Types
enum FrameType : uint8_t
{
    kFrameAtCommand = 0x08,
    kFrameTxRequest = 0x10,
    kFrameAtResponse = 0x88,
    kFrameModemStatus = 0x8A,
    kFrameTxStatus = 0x8B,
    kFrameRxPacket = 0x90
};

// AT Command Response status codes (0x88)
enum AtStatus : uint8_t
{
    kAtOk = 0x00,
    kAtError = 0x01,
    kAtInvalidCommand = 0x02,
    kAtInvalidParameter = 0x03
};

// Modem Status codes (0x8A)
enum ModemStatusCode : uint8_t
{
    kModemHardwareReset = 0x00,
    kModemWatchdogReset = 0x01,
    kModemJoinedNetwork = 0x02,
    kModemDisassociated = 0x03,
    kModemCoordinatorStarted = 0x06,
    kModemSecurityKeyUpdated = 0x07
};

// ZigBee Delivery Status codes (0x8B)
enum DeliveryStatus : uint8_t
{
    kDeliverySuccess = 0x00,
    kDeliveryMacAckFailure = 0x01,
    kDeliveryCcaFailure = 0x02,
    kDeliveryInvalidEndpoint = 0x15,
    kDeliveryNetworkAckFailure = 0x21,
    kDeliveryNotJoined = 0x22,
    kDeliverySelfAddressed = 0x23,
    kDeliveryAddressNotFound = 0x24,
    kDeliveryRouteNotFound = 0x25,
    kDeliveryPayloadTooLarge = 0x74
};

// Association Indication (AT AI) joined code
static constexpr uint8_t kAssocJoined = 0x00;

struct ApiFrame
{
    uint8_t type;
    uint16_t length;
    uint8_t data[kMaxFrameData];
    uint8_t checksum;
};

struct AtResponse
{
    uint8_t frameId;
    char cmd[3];
    uint8_t status;
    uint8_t value[64];
    uint8_t valueLen;
};

struct TxStatus
{
    uint8_t frameId;
    uint16_t destAddr16;
    uint8_t retryCount;
    uint8_t deliveryStatus;
    uint8_t discoveryStatus;
};

struct RxPacket
{
    uint64_t srcAddr64;
    uint16_t srcAddr16;
    uint8_t rxOptions;
    uint8_t payload[kMaxFrameData];
    uint16_t payloadSize;
};

struct ModemStatus
{
    uint8_t status;
};

//---------------------------------------------------------------------------------
// Pure protocol helpers (testable on host without Arduino dependencies)
//---------------------------------------------------------------------------------

uint8_t computeChecksum(const uint8_t *frameData, uint16_t len);
bool verifyChecksum(const uint8_t *frameData, uint16_t len, uint8_t checksum);

size_t buildAtCommandFrame(uint8_t frameId, const char cmd[2], const uint8_t *param, uint8_t paramLen, uint8_t *outBuf,
                           size_t outBufSize);

size_t buildTxRequestFrame(uint8_t frameId, uint64_t destAddr64, uint16_t destAddr16, uint8_t broadcastRadius,
                           uint8_t txOptions, const uint8_t *payload, uint16_t payloadLen, uint8_t *outBuf,
                           size_t outBufSize);

bool parseAtResponse(const ApiFrame &frame, AtResponse &out);
bool parseTxStatus(const ApiFrame &frame, TxStatus &out);
bool parseRxPacket(const ApiFrame &frame, RxPacket &out);
bool parseModemStatus(const ApiFrame &frame, ModemStatus &out);

// Hex utilities
int parseHexString(const char *hexStr, uint8_t *outBytes, size_t maxOutBytes);
bool parseHexUInt64(const char *hexStr, uint64_t &outValue);
bool parseHexUInt16(const char *hexStr, uint16_t &outValue);
void formatAddr64(uint64_t addr, char *outBuf, size_t outBufSize);

const char *deliveryStatusToString(uint8_t status);
const char *associationStatusToString(uint8_t status);

//---------------------------------------------------------------------------------
// Streaming API Mode 1 Frame Parser
//---------------------------------------------------------------------------------
class FrameParser
{
  public:
    FrameParser();
    void reset();
    bool feed(uint8_t byte, ApiFrame &outFrame);

  private:
    enum State : uint8_t
    {
        kWaitStart,
        kReadLenMsb,
        kReadLenLsb,
        kReadData,
        kReadChecksum
    };

    State _state;
    uint16_t _expectedLen;
    uint16_t _index;
    ApiFrame _current;
};

//---------------------------------------------------------------------------------
// Abstract serial port interface (implemented by Arduino HardwareSerial or host mock)
//---------------------------------------------------------------------------------
class ISerialPort
{
  public:
    virtual ~ISerialPort() = default;
    virtual bool begin(uint32_t baud) = 0;
    virtual int available() = 0;
    virtual int readByte() = 0;
    virtual size_t writeBytes(const uint8_t *data, size_t len) = 0;
    virtual void flushRx() = 0;
    virtual uint32_t millisNow() = 0;
    virtual void delayMs(uint32_t ms) = 0;
};

//---------------------------------------------------------------------------------
// XBee3 ZigBee API Mode 1 Driver
//---------------------------------------------------------------------------------
class Driver
{
  public:
    using RxCallback = void (*)(const RxPacket &, void *ctx);
    using TxStatusCallback = void (*)(const TxStatus &, void *ctx);
    using ModemStatusCallback = void (*)(const ModemStatus &, void *ctx);

    explicit Driver(ISerialPort *port);

    void setCallbacks(RxCallback onRx, TxStatusCallback onTx, ModemStatusCallback onModem, void *ctx = nullptr);

    bool begin(uint32_t baud);

    bool sendAtCommand(const char cmd[2], const uint8_t *param, uint8_t paramLen, AtResponse *resp = nullptr,
                       uint32_t timeoutMs = 1000);
    bool queryAtCommand(const char cmd[2], AtResponse &resp, uint32_t timeoutMs = 1000);

    bool readIeeeAddress(uint64_t &addr64);
    bool getAssociationStatus(uint8_t &aiStatus);
    bool isAssociated();

    bool writeConfig();
    bool applyChanges();
    bool networkReset();
    bool softwareReset();

    bool sendTxRequest(uint64_t destAddr64, const uint8_t *payload, uint16_t payloadLen, uint8_t *outFrameId = nullptr,
                       uint8_t txOptions = 0x00, uint8_t broadcastRadius = 0x00);

    void process();

  private:
    uint8_t nextFrameId();
    void dispatchFrame(const ApiFrame &frame);

    ISerialPort *_port;
    FrameParser _parser;
    uint8_t _frameId;

    RxCallback _onRx;
    TxStatusCallback _onTx;
    ModemStatusCallback _onModem;
    void *_cbCtx;
};

} // namespace flxXBee3
