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

/**
 * @brief Common abstract interface for radio telemetry transports (LoRaWAN, ZigBee, etc.).
 *
 * All implementations share the tag+value big-endian payload encoding documented in
 * docs/data_encoding.md, differing only in underlying radio link and max payload size.
 */
class flxRadioTransport
{
  public:
    virtual ~flxRadioTransport() = default;

    virtual bool connect(void) = 0;
    virtual void disconnect(void) = 0;
    virtual bool isConnected(void) = 0;

    virtual bool sendData(uint8_t tag, bool data) = 0;
    virtual bool sendData(uint8_t tag, int8_t data) = 0;
    virtual bool sendData(uint8_t tag, int16_t data) = 0;
    virtual bool sendData(uint8_t tag, int32_t data) = 0;
    virtual bool sendData(uint8_t tag, uint8_t data) = 0;
    virtual bool sendData(uint8_t tag, uint16_t data) = 0;
    virtual bool sendData(uint8_t tag, uint32_t data) = 0;
    virtual bool sendData(uint8_t tag, float data) = 0;
    virtual bool sendData(uint8_t tag, float data[2]) = 0;
    virtual bool sendData(uint8_t tag, const uint8_t *data, size_t len) = 0;

    virtual bool flushBuffer(void) = 0;
    virtual size_t maxPayloadSize(void) const = 0;
};
