/*
 *---------------------------------------------------------------------------------
 *
 * Copyright (c) 2024-2025, SparkFun Electronics Inc.
 *
 * SPDX-License-Identifier: MIT
 *
 *---------------------------------------------------------------------------------
 */

// Board specific things for the DataLogger..
#pragma once

#include <stdint.h>

// Pins

// Das User button
const uint8_t kNLBoardUserButton = 24;

// 3v3 pin
// const uint8_t kNLBoardEn3v3_SW = 32;

// SD Card CS Ping
const uint8_t kNLBoardSDCardCSPin = 13;

// LED Built in
const uint8_t kNLBoardLEDBuiltin = 25;

// RGB LED
const uint8_t kNLBoardLEDRGBBuiltin = 25;

// ZigBee transport conditional compilation (set -DFLX_ZIGBEE_ENABLED=0 to disable)
#ifndef FLX_ZIGBEE_ENABLED
#define FLX_ZIGBEE_ENABLED 1
#endif

// Default UART and baud rate for Digi XBee3 ZigBee 3.0 module
// Override with -DFLX_ZIGBEE_SERIAL=Serial2 for concurrent LoRaWAN + ZigBee operation
#ifndef FLX_ZIGBEE_SERIAL
#define FLX_ZIGBEE_SERIAL Serial1
#endif

#ifndef FLX_ZIGBEE_BAUD
#define FLX_ZIGBEE_BAUD 9600
#endif

