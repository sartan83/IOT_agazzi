# ZigBee Transport Architecture

This document records the Phase 0 architectural analysis and design decisions for adding native ZigBee 3.0 transport support to the SparkFun IoT Node (RP2350) firmware alongside the existing Digi XBee LR / LoRaWAN transport.

## 1. Evaluation of `XBeeArduino` (`felixgalindo/XBeeArduino`)

The firmware currently uses `XBeeArduino` (`<XBeeArduino.h>` / `<xbee_lr.h>`) to communicate with the on-board Digi XBee LR module. Inspection of the library source reveals:

| Capability | Status in `XBeeArduino` | Impact on ZigBee |
| :--- | :--- | :--- |
| API frame type enums (`0x10` TX Request, `0x90` RX Packet) | Declared in `xbee_api_frames.h` | Enum values exist, but not wired |
| `XBEE_STANDARD` constructor path (`XBeeArduino.cpp`) | Empty stub (`xbee_` remains `nullptr`) | Cannot instantiate a non-LoRa XBee |
| `sendData<T>()` | Explicit specialization only for `XBeeLRPacket_s` | Cannot send ZigBee `0x10` TX Request |
| `apiHandleFrame()` (`xbee_api_frames.c`) | Dispatches only `0x88`, `0x8A`, `0x89`, `0xD0`, `0xD1`, `0xD2` | Drops `0x90` (ZigBee RX) and `0x8B` (ZigBee Extended TX Status, not even defined) |
| ZigBee 3.0 AT commands (`SC`, `EE`, `EO`, `KY`, `OP`, `OI`, `CH`, `ZS`, `NP`, `FR`) | Missing from `xbee_at_cmds.h` | Cannot configure ZigBee 3.0 security, channel mask, or read operating PAN/channel |
| `apiSendAtCommand()` frame ID | Uses `frameIdCntr` before `apiSendFrame()` increments it | Frame ID mismatch risk in AT response matching |

### Decision: Native XBee3 API Mode 1 Driver

Rather than patching `XBeeArduino` or adding a third-party dependency, the firmware includes a self-contained, zero-dependency **Digi XBee3 ZigBee 3.0 API Mode 1 (`0x7E`, non-escaped)** driver (`flxXBee3ZigBeeDriver.{h,cpp}`):

- Supports `0x08` Local AT Command Request, `0x88` Local AT Command Response, `0x10` ZigBee Transmit Request (unicast & broadcast), `0x8B` Extended Transmit Status, `0x90` ZigBee Receive Packet, and `0x8A` Modem Status.
- Separates pure API frame encoding/decoding from UART I/O so the protocol layer can be unit-tested on host without hardware.
- Introduces zero new external Arduino library dependencies in `CMakeLists.txt` or CI.

## 2. Target Hardware & UART Coexistence

### Selected Target: Digi XBee3 with ZigBee 3.0 Firmware (`XB3-24Z8`)

- **Primary deployment (shared footprint — default):** A Digi XBee3 ZigBee 3.0 module (`AP=1` API Mode 1, `9600` baud default) mounted on the board's XBee socket wired to `Serial1` (`TX=GPIO18`, `RX=GPIO19`).
- **Dual-radio deployment (external coordinator/module on `Serial2`):** The RP2350 board variant (`pins_arduino.h`) exposes `Serial2` (`TX=GPIO8`, `RX=GPIO9`). Compiling with `-DFLX_ZIGBEE_SERIAL=Serial2` allows LoRaWAN (`Serial1`) and ZigBee (`Serial2`) to operate simultaneously.

### Runtime Exclusivity Policy

The application exposes a `Radio Transport` setting (`LoRaWAN`, `ZigBee`, `LoRaWAN + ZigBee`):

- When `FLX_ZIGBEE_SERIAL` is `Serial1` (default, shared UART), LoRaWAN and ZigBee are **mutually exclusive at runtime**. Selecting `LoRaWAN` disables and disconnects ZigBee; selecting `ZigBee` disables and disconnects LoRaWAN. Selecting `LoRaWAN + ZigBee` on a shared `Serial1` logs a warning and keeps only LoRaWAN active to prevent UART bus contention.
- When compiled with `-DFLX_ZIGBEE_SERIAL=Serial2` (dedicated UARTs), `LoRaWAN + ZigBee` activates both transports concurrently and each `onLogEvent()` publishes observations to both loggers.

## 3. Payload Format & Buffer Sizing

| Property | LoRaWAN (`flxLoRaWANDigi`) | ZigBee (`flxZigBeeDigi`) |
| :--- | :--- | :--- |
| Max RF payload buffer | `11` bytes (`kLoRaBufferLen`) | `84` bytes (`kZigBeeBufferLen`) |
| Encoding format | Tag (1B) + Big-Endian Value | **Identical** Tag (1B) + Big-Endian Value |
| Flush behavior | Sends fixed 11-byte zero-padded buffer | Sends exact `_currentOffset` used bytes (no trailing zero padding) |

### Rationale

- Digi XBee3 ZigBee 3.0 supports up to **84 bytes** of RF payload per frame with APS/network encryption enabled (`EE=1`, mandatory in ZigBee 3.0).
- Reusing the exact tag+value format documented in [Data Encoding](data_encoding.md) guarantees **100% decoder compatibility** across LoRaWAN and ZigBee receivers (XBee3 coordinator, Python/Node-RED scripts, or zigbee2mqtt custom converters), while reducing multi-sensor observation overhead by up to 7x fewer RF frames.
- Sending only `_currentOffset` bytes on `flushBuffer()` avoids trailing `0x00` padding bytes that could be misinterpreted as empty tags by a generic stream decoder.

## 4. Transport Abstraction

Both `flxLoRaWANDigi` and `flxZigBeeDigi` implement the common `flxRadioTransport` interface (`sfeIoTNodeLoRaWAN/flxRadioTransport.h`):

- `connect()`, `disconnect()`, `isConnected()`
- Typed `sendData(uint8_t tag, ...)` overloads (`bool`, `int8_t`, `int16_t`, `int32_t`, `uint8_t`, `uint16_t`, `uint32_t`, `float`, `float[2]`, raw byte buffer)
- `flushBuffer()` and `maxPayloadSize()`

Each transport retains its dedicated Flux `flxActionType` class (`flxLoRaWANDigi` / `flxZigBeeDigi`) and logger (`flxLoRaWANLogger` / `flxZigBeeLogger`) so Flux settings serialization (`flxStorageKVPPref`), serial menu pages, and backward compatibility with existing saved preferences remain completely intact.

## 5. Conditional Compilation

ZigBee support is controlled by compile-time macros in `sfeNLBoard.h` (overridable via `compiler.cpp.extra_flags`):

- `FLX_ZIGBEE_ENABLED` — defaults to `1`. Set `-DFLX_ZIGBEE_ENABLED=0` to compile a LoRaWAN-only firmware binary with zero ZigBee code or RAM overhead.
- `FLX_ZIGBEE_SERIAL` — defaults to `Serial1`. Set `-DFLX_ZIGBEE_SERIAL=Serial2` for concurrent dual-radio operation.
- `FLX_ZIGBEE_BAUD` — defaults to `9600`.
