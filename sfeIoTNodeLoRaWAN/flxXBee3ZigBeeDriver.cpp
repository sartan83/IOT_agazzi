/*
 *---------------------------------------------------------------------------------
 *
 * Copyright (c) 2024-2026, SparkFun Electronics Inc.
 *
 * SPDX-License-Identifier: MIT
 *
 *---------------------------------------------------------------------------------
 */

#include "flxXBee3ZigBeeDriver.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

namespace flxXBee3
{

uint8_t computeChecksum(const uint8_t *frameData, uint16_t len)
{
    uint8_t sum = 0;
    for (uint16_t i = 0; i < len; i++)
        sum = static_cast<uint8_t>(sum + frameData[i]);
    return static_cast<uint8_t>(0xFF - sum);
}

bool verifyChecksum(const uint8_t *frameData, uint16_t len, uint8_t checksum)
{
    uint8_t sum = checksum;
    for (uint16_t i = 0; i < len; i++)
        sum = static_cast<uint8_t>(sum + frameData[i]);
    return sum == 0xFF;
}

size_t buildAtCommandFrame(uint8_t frameId, const char cmd[2], const uint8_t *param, uint8_t paramLen, uint8_t *outBuf,
                           size_t outBufSize)
{
    if (!cmd || !outBuf)
        return 0;

    // Frame data: [type=0x08][frameId][cmd0][cmd1][param...]
    const uint16_t dataLen = static_cast<uint16_t>(4 + paramLen);
    const size_t totalLen = static_cast<size_t>(dataLen) + 4; // 0x7E + len(2) + data + checksum(1)

    if (dataLen > kMaxFrameData || totalLen > outBufSize)
        return 0;

    outBuf[0] = kStartDelimiter;
    outBuf[1] = static_cast<uint8_t>((dataLen >> 8) & 0xFF);
    outBuf[2] = static_cast<uint8_t>(dataLen & 0xFF);
    outBuf[3] = kFrameAtCommand;
    outBuf[4] = frameId;
    outBuf[5] = static_cast<uint8_t>(cmd[0]);
    outBuf[6] = static_cast<uint8_t>(cmd[1]);

    if (paramLen > 0 && param != nullptr)
        memcpy(&outBuf[7], param, paramLen);

    outBuf[3 + dataLen] = computeChecksum(&outBuf[3], dataLen);
    return totalLen;
}

size_t buildTxRequestFrame(uint8_t frameId, uint64_t destAddr64, uint16_t destAddr16, uint8_t broadcastRadius,
                           uint8_t txOptions, const uint8_t *payload, uint16_t payloadLen, uint8_t *outBuf,
                           size_t outBufSize)
{
    if (!outBuf || (payloadLen > 0 && !payload))
        return 0;

    // Frame data: [0x10][frameId][dest64:8][dest16:2][radius:1][options:1][payload...]
    const uint16_t dataLen = static_cast<uint16_t>(14 + payloadLen);
    const size_t totalLen = static_cast<size_t>(dataLen) + 4;

    if (dataLen > kMaxFrameData || totalLen > outBufSize)
        return 0;

    size_t pos = 0;
    outBuf[pos++] = kStartDelimiter;
    outBuf[pos++] = static_cast<uint8_t>((dataLen >> 8) & 0xFF);
    outBuf[pos++] = static_cast<uint8_t>(dataLen & 0xFF);
    outBuf[pos++] = kFrameTxRequest;
    outBuf[pos++] = frameId;

    for (int shift = 56; shift >= 0; shift -= 8)
        outBuf[pos++] = static_cast<uint8_t>((destAddr64 >> shift) & 0xFF);

    outBuf[pos++] = static_cast<uint8_t>((destAddr16 >> 8) & 0xFF);
    outBuf[pos++] = static_cast<uint8_t>(destAddr16 & 0xFF);
    outBuf[pos++] = broadcastRadius;
    outBuf[pos++] = txOptions;

    if (payloadLen > 0)
    {
        memcpy(&outBuf[pos], payload, payloadLen);
        pos += payloadLen;
    }

    outBuf[pos++] = computeChecksum(&outBuf[3], dataLen);
    return pos;
}

bool parseAtResponse(const ApiFrame &frame, AtResponse &out)
{
    if (frame.type != kFrameAtResponse || frame.length < 5)
        return false;

    out.frameId = frame.data[1];
    out.cmd[0] = static_cast<char>(frame.data[2]);
    out.cmd[1] = static_cast<char>(frame.data[3]);
    out.cmd[2] = '\0';
    out.status = frame.data[4];

    uint16_t valLen = static_cast<uint16_t>(frame.length - 5);
    if (valLen > sizeof(out.value))
        valLen = sizeof(out.value);

    out.valueLen = static_cast<uint8_t>(valLen);
    if (valLen > 0)
        memcpy(out.value, &frame.data[5], valLen);

    return true;
}

bool parseTxStatus(const ApiFrame &frame, TxStatus &out)
{
    if (frame.type != kFrameTxStatus || frame.length < 7)
        return false;

    out.frameId = frame.data[1];
    out.destAddr16 = static_cast<uint16_t>((static_cast<uint16_t>(frame.data[2]) << 8) | frame.data[3]);
    out.retryCount = frame.data[4];
    out.deliveryStatus = frame.data[5];
    out.discoveryStatus = frame.data[6];
    return true;
}

bool parseRxPacket(const ApiFrame &frame, RxPacket &out)
{
    // [0x90][src64:8][src16:2][options:1][payload...]
    if (frame.type != kFrameRxPacket || frame.length < 12)
        return false;

    uint64_t addr64 = 0;
    for (int i = 0; i < 8; i++)
        addr64 = (addr64 << 8) | frame.data[1 + i];

    out.srcAddr64 = addr64;
    out.srcAddr16 = static_cast<uint16_t>((static_cast<uint16_t>(frame.data[9]) << 8) | frame.data[10]);
    out.rxOptions = frame.data[11];

    uint16_t payloadLen = static_cast<uint16_t>(frame.length - 12);
    if (payloadLen > sizeof(out.payload))
        payloadLen = sizeof(out.payload);

    out.payloadSize = payloadLen;
    if (payloadLen > 0)
        memcpy(out.payload, &frame.data[12], payloadLen);

    return true;
}

bool parseModemStatus(const ApiFrame &frame, ModemStatus &out)
{
    if (frame.type != kFrameModemStatus || frame.length < 2)
        return false;

    out.status = frame.data[1];
    return true;
}

static int hexNibble(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F')
        return 10 + (c - 'A');
    return -1;
}

int parseHexString(const char *hexStr, uint8_t *outBytes, size_t maxOutBytes)
{
    if (!hexStr || !outBytes || maxOutBytes == 0)
        return -1;

    // Skip leading whitespace
    while (*hexStr && isspace(static_cast<unsigned char>(*hexStr)))
        hexStr++;

    // Optional 0x / 0X prefix
    if (hexStr[0] == '0' && (hexStr[1] == 'x' || hexStr[1] == 'X'))
        hexStr += 2;

    // Extract clean hex digits (allow ':' or '-' or spaces as separators)
    char clean[128];
    size_t cleanLen = 0;
    for (const char *p = hexStr; *p != '\0'; ++p)
    {
        if (*p == ':' || *p == '-' || isspace(static_cast<unsigned char>(*p)))
            continue;
        if (hexNibble(*p) < 0)
            return -1;
        if (cleanLen >= sizeof(clean) - 1)
            return -1;
        clean[cleanLen++] = *p;
    }

    if (cleanLen == 0)
        return 0;

    // Pad odd number of nibbles with leading '0'
    size_t numBytes = (cleanLen + 1) / 2;
    if (numBytes > maxOutBytes)
        return -1;

    size_t srcIdx = 0;
    size_t dstIdx = 0;
    if (cleanLen % 2 == 1)
    {
        outBytes[dstIdx++] = static_cast<uint8_t>(hexNibble(clean[srcIdx++]));
    }

    while (srcIdx < cleanLen)
    {
        int hi = hexNibble(clean[srcIdx++]);
        int lo = hexNibble(clean[srcIdx++]);
        outBytes[dstIdx++] = static_cast<uint8_t>((hi << 4) | lo);
    }

    return static_cast<int>(dstIdx);
}

bool parseHexUInt64(const char *hexStr, uint64_t &outValue)
{
    uint8_t bytes[8];
    int len = parseHexString(hexStr, bytes, sizeof(bytes));
    if (len <= 0)
        return false;

    uint64_t val = 0;
    for (int i = 0; i < len; i++)
        val = (val << 8) | bytes[i];

    outValue = val;
    return true;
}

bool parseHexUInt16(const char *hexStr, uint16_t &outValue)
{
    uint8_t bytes[2];
    int len = parseHexString(hexStr, bytes, sizeof(bytes));
    if (len <= 0)
        return false;

    uint16_t val = 0;
    for (int i = 0; i < len; i++)
        val = static_cast<uint16_t>((val << 8) | bytes[i]);

    outValue = val;
    return true;
}

void formatAddr64(uint64_t addr, char *outBuf, size_t outBufSize)
{
    if (!outBuf || outBufSize < 17)
        return;

    uint32_t hi = static_cast<uint32_t>((addr >> 32) & 0xFFFFFFFFUL);
    uint32_t lo = static_cast<uint32_t>(addr & 0xFFFFFFFFUL);
    snprintf(outBuf, outBufSize, "%08lX%08lX", static_cast<unsigned long>(hi), static_cast<unsigned long>(lo));
}

const char *deliveryStatusToString(uint8_t status)
{
    switch (status)
    {
    case kDeliverySuccess:
        return "Success";
    case kDeliveryMacAckFailure:
        return "MAC ACK Failure";
    case kDeliveryCcaFailure:
        return "CCA Failure";
    case kDeliveryInvalidEndpoint:
        return "Invalid Endpoint";
    case kDeliveryNetworkAckFailure:
        return "Network ACK Failure";
    case kDeliveryNotJoined:
        return "Not Joined";
    case kDeliverySelfAddressed:
        return "Self-Addressed";
    case kDeliveryAddressNotFound:
        return "Address Not Found";
    case kDeliveryRouteNotFound:
        return "Route Not Found";
    case kDeliveryPayloadTooLarge:
        return "Payload Too Large";
    default:
        return "Unknown Error";
    }
}

const char *associationStatusToString(uint8_t status)
{
    switch (status)
    {
    case 0x00:
        return "Joined";
    case 0x21:
        return "Scan Found No PANs";
    case 0x22:
        return "Scan Found No Valid PANs";
    case 0x23:
        return "Valid Coordinator/Router Found, Join Not Allowed";
    case 0x24:
        return "No Joinable Beacons Found";
    case 0x27:
        return "Node Joining Attempt Failed";
    case 0x2A:
        return "Coordinator Start Attempt Failed";
    case 0xFF:
        return "Scanning / Initializing";
    default:
        return "Not Associated";
    }
}

//---------------------------------------------------------------------------------
// FrameParser
//---------------------------------------------------------------------------------

FrameParser::FrameParser() : _state{kWaitStart}, _expectedLen{0}, _index{0}
{
    memset(&_current, 0, sizeof(_current));
}

void FrameParser::reset()
{
    _state = kWaitStart;
    _expectedLen = 0;
    _index = 0;
    memset(&_current, 0, sizeof(_current));
}

bool FrameParser::feed(uint8_t byte, ApiFrame &outFrame)
{
    switch (_state)
    {
    case kWaitStart:
        if (byte == kStartDelimiter)
        {
            _state = kReadLenMsb;
            _expectedLen = 0;
            _index = 0;
        }
        return false;

    case kReadLenMsb:
        _expectedLen = static_cast<uint16_t>(static_cast<uint16_t>(byte) << 8);
        _state = kReadLenLsb;
        return false;

    case kReadLenLsb:
        _expectedLen = static_cast<uint16_t>(_expectedLen | byte);
        if (_expectedLen == 0 || _expectedLen > kMaxFrameData)
        {
            // Invalid length; resync (if byte itself is 0x7E, treat as new start)
            _state = (byte == kStartDelimiter) ? kReadLenMsb : kWaitStart;
            return false;
        }
        _index = 0;
        _state = kReadData;
        return false;

    case kReadData:
        _current.data[_index++] = byte;
        if (_index >= _expectedLen)
            _state = kReadChecksum;
        return false;

    case kReadChecksum:
        _current.length = _expectedLen;
        _current.type = _current.data[0];
        _current.checksum = byte;
        _state = kWaitStart;

        if (verifyChecksum(_current.data, _current.length, _current.checksum))
        {
            outFrame = _current;
            return true;
        }
        return false;
    }

    _state = kWaitStart;
    return false;
}

//---------------------------------------------------------------------------------
// Driver
//---------------------------------------------------------------------------------

Driver::Driver(ISerialPort *port)
    : _port{port}, _frameId{0}, _onRx{nullptr}, _onTx{nullptr}, _onModem{nullptr}, _cbCtx{nullptr}
{
}

void Driver::setCallbacks(RxCallback onRx, TxStatusCallback onTx, ModemStatusCallback onModem, void *ctx)
{
    _onRx = onRx;
    _onTx = onTx;
    _onModem = onModem;
    _cbCtx = ctx;
}

bool Driver::begin(uint32_t baud)
{
    if (!_port)
        return false;
    _parser.reset();
    return _port->begin(baud);
}

uint8_t Driver::nextFrameId()
{
    _frameId++;
    if (_frameId == 0)
        _frameId = 1;
    return _frameId;
}

void Driver::dispatchFrame(const ApiFrame &frame)
{
    switch (frame.type)
    {
    case kFrameRxPacket: {
        RxPacket pkt;
        if (_onRx && parseRxPacket(frame, pkt))
            _onRx(pkt, _cbCtx);
        break;
    }
    case kFrameTxStatus: {
        TxStatus status;
        if (_onTx && parseTxStatus(frame, status))
            _onTx(status, _cbCtx);
        break;
    }
    case kFrameModemStatus: {
        ModemStatus ms;
        if (_onModem && parseModemStatus(frame, ms))
            _onModem(ms, _cbCtx);
        break;
    }
    default:
        break;
    }
}

bool Driver::sendAtCommand(const char cmd[2], const uint8_t *param, uint8_t paramLen, AtResponse *resp,
                           uint32_t timeoutMs)
{
    if (!_port || !cmd)
        return false;

    uint8_t txBuf[kMaxFrameData + 4];
    uint8_t fid = nextFrameId();
    size_t frameLen = buildAtCommandFrame(fid, cmd, param, paramLen, txBuf, sizeof(txBuf));
    if (frameLen == 0)
        return false;

    if (_port->writeBytes(txBuf, frameLen) != frameLen)
        return false;

    uint32_t startMs = _port->millisNow();
    ApiFrame frame;
    while ((_port->millisNow() - startMs) < timeoutMs)
    {
        while (_port->available() > 0)
        {
            int ch = _port->readByte();
            if (ch < 0)
                break;

            if (_parser.feed(static_cast<uint8_t>(ch), frame))
            {
                if (frame.type == kFrameAtResponse)
                {
                    AtResponse parsed;
                    if (parseAtResponse(frame, parsed) && parsed.frameId == fid && parsed.cmd[0] == cmd[0] &&
                        parsed.cmd[1] == cmd[1])
                    {
                        if (resp)
                            *resp = parsed;
                        return parsed.status == kAtOk;
                    }
                }
                else
                {
                    dispatchFrame(frame);
                }
            }
        }
        _port->delayMs(1);
    }

    return false;
}

bool Driver::queryAtCommand(const char cmd[2], AtResponse &resp, uint32_t timeoutMs)
{
    return sendAtCommand(cmd, nullptr, 0, &resp, timeoutMs);
}

bool Driver::readIeeeAddress(uint64_t &addr64)
{
    AtResponse shResp;
    AtResponse slResp;
    if (!queryAtCommand("SH", shResp) || shResp.valueLen != 4)
        return false;
    if (!queryAtCommand("SL", slResp) || slResp.valueLen != 4)
        return false;

    uint64_t addr = 0;
    for (int i = 0; i < 4; i++)
        addr = (addr << 8) | shResp.value[i];
    for (int i = 0; i < 4; i++)
        addr = (addr << 8) | slResp.value[i];

    addr64 = addr;
    return true;
}

bool Driver::getAssociationStatus(uint8_t &aiStatus)
{
    AtResponse resp;
    if (!queryAtCommand("AI", resp) || resp.valueLen < 1)
        return false;

    aiStatus = resp.value[0];
    return true;
}

bool Driver::isAssociated()
{
    uint8_t ai = 0xFF;
    return getAssociationStatus(ai) && (ai == kAssocJoined);
}

bool Driver::writeConfig()
{
    return sendAtCommand("WR", nullptr, 0, nullptr, 1500);
}

bool Driver::applyChanges()
{
    return sendAtCommand("AC", nullptr, 0, nullptr, 1000);
}

bool Driver::networkReset()
{
    uint8_t localOnly = 0x00;
    return sendAtCommand("NR", &localOnly, 1, nullptr, 1500);
}

bool Driver::softwareReset()
{
    return sendAtCommand("FR", nullptr, 0, nullptr, 1500);
}

bool Driver::sendTxRequest(uint64_t destAddr64, const uint8_t *payload, uint16_t payloadLen, uint8_t *outFrameId,
                           uint8_t txOptions, uint8_t broadcastRadius)
{
    if (!_port || !payload || payloadLen == 0 || payloadLen > kMaxRfPayload)
        return false;

    uint8_t txBuf[kMaxFrameData + 4];
    uint8_t fid = nextFrameId();
    size_t frameLen = buildTxRequestFrame(fid, destAddr64, kUnknownAddr16, broadcastRadius, txOptions, payload,
                                          payloadLen, txBuf, sizeof(txBuf));
    if (frameLen == 0)
        return false;

    if (_port->writeBytes(txBuf, frameLen) != frameLen)
        return false;

    if (outFrameId)
        *outFrameId = fid;

    return true;
}

void Driver::process()
{
    if (!_port)
        return;

    ApiFrame frame;
    while (_port->available() > 0)
    {
        int ch = _port->readByte();
        if (ch < 0)
            break;

        if (_parser.feed(static_cast<uint8_t>(ch), frame))
            dispatchFrame(frame);
    }
}

} // namespace flxXBee3
