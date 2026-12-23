/*
 * Host unit tests for Digi XBee3 ZigBee 3.0 API Mode 1 driver (flxXBee3ZigBeeDriver)
 * Compile & run:
 *   g++ -std=c++17 -Wall -Wextra -Werror -I sfeIoTNodeLoRaWAN \
 *       tests/test_zigbee_driver.cpp sfeIoTNodeLoRaWAN/flxXBee3ZigBeeDriver.cpp \
 *       -o /tmp/test_zigbee_driver && /tmp/test_zigbee_driver
 */

#include "flxXBee3ZigBeeDriver.h"

#include <assert.h>
#include <deque>
#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>

using namespace flxXBee3;

//---------------------------------------------------------------------------------
// In-memory mock XBee3 ZigBee module + Coordinator simulator
//---------------------------------------------------------------------------------
class MockXBee3Serial : public ISerialPort
{
  public:
    bool associated = true;
    uint8_t aiCode = 0x00;
    uint64_t ieeeAddr = 0x0013A20041C2B3D4ULL;
    uint8_t deliveryStatusToReturn = kDeliverySuccess;

    std::vector<std::string> seenAtCommands;
    std::vector<std::vector<uint8_t>> receivedTxPayloads;
    std::vector<uint64_t> receivedTxDestAddrs;

    bool begin(uint32_t) override
    {
        return true;
    }

    int available() override
    {
        return static_cast<int>(_rxQueue.size());
    }

    int readByte() override
    {
        if (_rxQueue.empty())
            return -1;
        uint8_t b = _rxQueue.front();
        _rxQueue.pop_front();
        return b;
    }

    void flushRx() override
    {
        _rxQueue.clear();
    }

    uint32_t millisNow() override
    {
        return _nowMs;
    }

    void delayMs(uint32_t ms) override
    {
        _nowMs += ms;
    }

    void enqueueRxFrame(const uint8_t *frameData, uint16_t len)
    {
        _rxQueue.push_back(kStartDelimiter);
        _rxQueue.push_back(static_cast<uint8_t>((len >> 8) & 0xFF));
        _rxQueue.push_back(static_cast<uint8_t>(len & 0xFF));
        for (uint16_t i = 0; i < len; i++)
            _rxQueue.push_back(frameData[i]);
        _rxQueue.push_back(computeChecksum(frameData, len));
    }

    void injectDownlink(uint64_t srcAddr64, uint16_t srcAddr16, const uint8_t *payload, uint16_t payloadLen)
    {
        std::vector<uint8_t> data;
        data.push_back(kFrameRxPacket);
        for (int shift = 56; shift >= 0; shift -= 8)
            data.push_back(static_cast<uint8_t>((srcAddr64 >> shift) & 0xFF));
        data.push_back(static_cast<uint8_t>((srcAddr16 >> 8) & 0xFF));
        data.push_back(static_cast<uint8_t>(srcAddr16 & 0xFF));
        data.push_back(0x01); // Packet acknowledged
        for (uint16_t i = 0; i < payloadLen; i++)
            data.push_back(payload[i]);
        enqueueRxFrame(data.data(), static_cast<uint16_t>(data.size()));
    }

    void injectModemStatus(uint8_t status)
    {
        uint8_t data[2] = {kFrameModemStatus, status};
        enqueueRxFrame(data, 2);
    }

    size_t writeBytes(const uint8_t *data, size_t len) override
    {
        ApiFrame frame;
        for (size_t i = 0; i < len; i++)
        {
            if (_txParser.feed(data[i], frame))
                handleHostFrame(frame);
        }
        return len;
    }

  private:
    void handleHostFrame(const ApiFrame &frame)
    {
        if (frame.type == kFrameAtCommand && frame.length >= 4)
        {
            uint8_t fid = frame.data[1];
            char cmd[3] = {static_cast<char>(frame.data[2]), static_cast<char>(frame.data[3]), '\0'};
            seenAtCommands.push_back(std::string(cmd));

            std::vector<uint8_t> resp = {kFrameAtResponse, fid, static_cast<uint8_t>(cmd[0]),
                                         static_cast<uint8_t>(cmd[1]), kAtOk};

            if (strcmp(cmd, "SH") == 0)
            {
                for (int shift = 56; shift >= 32; shift -= 8)
                    resp.push_back(static_cast<uint8_t>((ieeeAddr >> shift) & 0xFF));
            }
            else if (strcmp(cmd, "SL") == 0)
            {
                for (int shift = 24; shift >= 0; shift -= 8)
                    resp.push_back(static_cast<uint8_t>((ieeeAddr >> shift) & 0xFF));
            }
            else if (strcmp(cmd, "AI") == 0)
            {
                resp.push_back(associated ? kAssocJoined : aiCode);
            }

            enqueueRxFrame(resp.data(), static_cast<uint16_t>(resp.size()));
        }
        else if (frame.type == kFrameTxRequest && frame.length >= 14)
        {
            uint8_t fid = frame.data[1];
            uint64_t dest64 = 0;
            for (int i = 0; i < 8; i++)
                dest64 = (dest64 << 8) | frame.data[2 + i];

            receivedTxDestAddrs.push_back(dest64);
            std::vector<uint8_t> payload(frame.data + 14, frame.data + frame.length);
            receivedTxPayloads.push_back(payload);

            // Respond with 0x8B Extended Transmit Status
            uint8_t txStatus[7] = {kFrameTxStatus,
                                   fid,
                                   0x00,
                                   0x00, // dest16 = 0x0000 (coordinator)
                                   0x00, // retries
                                   associated ? deliveryStatusToReturn : static_cast<uint8_t>(kDeliveryNotJoined),
                                   0x00};
            enqueueRxFrame(txStatus, sizeof(txStatus));
        }
    }

    std::deque<uint8_t> _rxQueue;
    FrameParser _txParser;
    uint32_t _nowMs = 0;
};

//---------------------------------------------------------------------------------
// Tests
//---------------------------------------------------------------------------------

static void testChecksumAndFrames()
{
    uint8_t buf[64];
    uint8_t pan[2] = {0x12, 0x34};
    size_t n = buildAtCommandFrame(0x01, "ID", pan, 2, buf, sizeof(buf));
    assert(n == 10); // 7E + len(2) + type(1) + fid(1) + ID(2) + param(2) + cksum(1)
    assert(buf[0] == 0x7E);
    assert(buf[1] == 0x00 && buf[2] == 0x06);
    assert(buf[3] == kFrameAtCommand);
    assert(verifyChecksum(&buf[3], 6, buf[9]));

    // Build 0x10 TX Request
    uint8_t payload[5] = {0x0A, 0x41, 0xB8, 0x00, 0x00}; // Tag 10 (TempC), float 23.0 big-endian
    n = buildTxRequestFrame(0x05, kCoordAddr64, kUnknownAddr16, 0x00, 0x00, payload, sizeof(payload), buf, sizeof(buf));
    assert(n == 23); // 4 + 14 + 5
    assert(buf[3] == kFrameTxRequest);
    assert(buf[4] == 0x05);
    assert(verifyChecksum(&buf[3], 19, buf[22]));

    // Feed through FrameParser with leading garbage bytes
    FrameParser parser;
    ApiFrame out;
    assert(!parser.feed(0xFF, out));
    assert(!parser.feed(0x00, out));
    bool gotFrame = false;
    for (size_t i = 0; i < n; i++)
        gotFrame = parser.feed(buf[i], out);
    assert(gotFrame);
    assert(out.type == kFrameTxRequest);
    assert(out.length == 19);

    // Corrupt checksum must be rejected
    buf[22] ^= 0x01;
    gotFrame = false;
    for (size_t i = 0; i < n; i++)
        gotFrame = parser.feed(buf[i], out);
    assert(!gotFrame);

    printf("[PASS] testChecksumAndFrames\n");
}

static void testHexParsing()
{
    uint64_t val64 = 0;
    assert(parseHexUInt64("0013A20041C2B3D4", val64) && val64 == 0x0013A20041C2B3D4ULL);
    assert(parseHexUInt64("0x000000000000FFFF", val64) && val64 == kBroadcastAddr64);
    assert(parseHexUInt64("00:13:A2:00:41:C2:B3:D4", val64) && val64 == 0x0013A20041C2B3D4ULL);
    assert(parseHexUInt64("0", val64) && val64 == 0ULL);
    assert(!parseHexUInt64("ZZZZ", val64));
    assert(!parseHexUInt64("", val64));

    uint16_t mask = 0;
    assert(parseHexUInt16("7FFF", mask) && mask == 0x7FFF);
    assert(parseHexUInt16("0x0800", mask) && mask == 0x0800);
    assert(!parseHexUInt16("12345", mask));

    uint8_t key[16];
    int keyLen = parseHexString("5A6967426565416C6C69616E63653039", key, sizeof(key));
    assert(keyLen == 16);
    assert(memcmp(key, "ZigBeeAlliance09", 16) == 0);

    char addrStr[18];
    formatAddr64(0x0013A20041C2B3D4ULL, addrStr, sizeof(addrStr));
    assert(strcmp(addrStr, "0013A20041C2B3D4") == 0);

    printf("[PASS] testHexParsing\n");
}

static void testEndToEndJoinTxRxReconnect()
{
    MockXBee3Serial mock;
    Driver driver(&mock);

    struct CbState
    {
        int rxCount = 0;
        int txOkCount = 0;
        int txFailCount = 0;
        int disassocCount = 0;
        int joinedCount = 0;
        uint8_t lastRxPayload[16] = {0};
        uint16_t lastRxLen = 0;
    } state;

    driver.setCallbacks(
        [](const RxPacket &pkt, void *ctx) {
            auto *s = static_cast<CbState *>(ctx);
            s->rxCount++;
            s->lastRxLen = pkt.payloadSize;
            memcpy(s->lastRxPayload, pkt.payload, pkt.payloadSize);
        },
        [](const TxStatus &st, void *ctx) {
            auto *s = static_cast<CbState *>(ctx);
            if (st.deliveryStatus == kDeliverySuccess)
                s->txOkCount++;
            else
                s->txFailCount++;
        },
        [](const ModemStatus &ms, void *ctx) {
            auto *s = static_cast<CbState *>(ctx);
            if (ms.status == kModemDisassociated)
                s->disassocCount++;
            else if (ms.status == kModemJoinedNetwork)
                s->joinedCount++;
        },
        &state);

    assert(driver.begin(9600));

    // 1. Read IEEE 64-bit address (SH + SL)
    uint64_t addr = 0;
    assert(driver.readIeeeAddress(addr));
    assert(addr == 0x0013A20041C2B3D4ULL);

    // 2. Configure ZigBee 3.0 parameters (ID, SC, NI, EE, KY, WR, AC)
    uint8_t pan[2] = {0xAB, 0xCD};
    uint8_t sc[2] = {0x7F, 0xFF};
    uint8_t ee = 0x01;
    assert(driver.sendAtCommand("ID", pan, 2));
    assert(driver.sendAtCommand("SC", sc, 2));
    assert(driver.sendAtCommand("NI", reinterpret_cast<const uint8_t *>("IoTNode"), 7));
    assert(driver.sendAtCommand("EE", &ee, 1));
    assert(driver.writeConfig());
    assert(driver.applyChanges());

    // 3. Verify join (AI == 0x00)
    assert(driver.isAssociated());

    // 4. Send 84-byte tag+value telemetry payload to Coordinator (unicast) and Broadcast
    uint8_t telemetry[80];
    for (int i = 0; i < 16; i++)
    {
        telemetry[i * 5 + 0] = 0x0A; // TempC tag
        telemetry[i * 5 + 1] = 0x41;
        telemetry[i * 5 + 2] = 0xB8;
        telemetry[i * 5 + 3] = 0x00;
        telemetry[i * 5 + 4] = static_cast<uint8_t>(i);
    }
    uint8_t fid = 0;
    assert(driver.sendTxRequest(kCoordAddr64, telemetry, sizeof(telemetry), &fid));
    driver.process();
    assert(state.txOkCount == 1);
    assert(mock.receivedTxDestAddrs.size() == 1 && mock.receivedTxDestAddrs[0] == kCoordAddr64);
    assert(mock.receivedTxPayloads[0].size() == 80);

    // Oversized payload (> 84 bytes) must be rejected cleanly
    uint8_t tooBig[85] = {0};
    assert(!driver.sendTxRequest(kCoordAddr64, tooBig, sizeof(tooBig)));

    // Broadcast send
    uint8_t bcastPayload[5] = {0x08, 0x42, 0x48, 0x00, 0x00};
    assert(driver.sendTxRequest(kBroadcastAddr64, bcastPayload, sizeof(bcastPayload)));
    driver.process();
    assert(state.txOkCount == 2);
    assert(mock.receivedTxDestAddrs[1] == kBroadcastAddr64);

    // 5. Receive downlink LED command (0x01, R, G, B)
    uint8_t ledCmd[4] = {0x01, 0x00, 0xFF, 0x80};
    mock.injectDownlink(0x0013A20099887766ULL, 0x0000, ledCmd, sizeof(ledCmd));
    driver.process();
    assert(state.rxCount == 1);
    assert(state.lastRxLen == 4);
    assert(memcmp(state.lastRxPayload, ledCmd, 4) == 0);

    // 6. Simulate network loss (Modem Status 0x03 + AI=0x22) and reconnect
    mock.associated = false;
    mock.aiCode = 0x22;
    mock.injectModemStatus(kModemDisassociated);
    driver.process();
    assert(state.disassocCount == 1);
    assert(!driver.isAssociated());

    // TX while disassociated reports failure (0x22 Not Joined)
    assert(driver.sendTxRequest(kCoordAddr64, bcastPayload, sizeof(bcastPayload)));
    driver.process();
    assert(state.txFailCount == 1);

    // Coordinator returns -> reconnect succeeds
    mock.associated = true;
    mock.injectModemStatus(kModemJoinedNetwork);
    driver.process();
    assert(state.joinedCount == 1);
    assert(driver.isAssociated());

    printf("[PASS] testEndToEndJoinTxRxReconnect\n");
}

int main()
{
    testChecksumAndFrames();
    testHexParsing();
    testEndToEndJoinTxRxReconnect();
    printf("All ZigBee driver unit tests passed!\n");
    return 0;
}
