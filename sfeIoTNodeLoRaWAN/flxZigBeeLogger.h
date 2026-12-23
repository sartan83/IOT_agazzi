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

#include <initializer_list>
#include <vector>

#include "flxZigBeeDigi.h"
#include <Flux/flxCore.h>

class flxZigBeeLogger : public flxActionType<flxZigBeeLogger>
{
  public:
    flxZigBeeLogger();

    void logObservation(void);

    void listen(flxSignalVoid &theEvent)
    {
        theEvent.call(this, &flxZigBeeLogger::logObservation);
    }

    template <typename T> void logObservation(T value)
    {
        (void)value;
        logObservation();
    }

    template <typename T> void listen(T &theEvent)
    {
        theEvent.call(this, &flxZigBeeLogger::logObservation<typename T::value_type>);
    }

    template <typename... Args> void add(flxDevice &a1, Args &&...args)
    {
        va_add(a1, args...);
    }

    template <typename... Args> void add(flxDevice *a1, Args &&...args)
    {
        va_add(a1, args...);
    }

    template <typename... Args> void remove(flxDevice &a1, Args &&...args)
    {
        va_remove(a1, args...);
    }

    template <typename... Args> void remove(flxDevice *a1, Args &&...args)
    {
        va_remove(a1, args...);
    }

    void setZigBee(flxZigBeeDigi &pZigBee)
    {
        setZigBee(&pZigBee);
    }

    void setZigBee(flxZigBeeDigi *pZigBee)
    {
        _pZigBee = pZigBee;
    }

  private:
    flxDeviceContainer _devicesToLog;

    void va_add()
    {
    }

    template <typename T, typename... Args> void va_add(T *a1, Args &&...args)
    {
        _add(a1);
        va_add(args...);
    }

    template <typename T, typename... Args> void va_add(T &a1, Args &&...args)
    {
        _add(a1);
        va_add(args...);
    }

    void va_remove()
    {
    }

    template <typename T, typename... Args> void va_remove(T *a1, Args &&...args)
    {
        _remove(a1);
        va_remove(args...);
    }

    template <typename T, typename... Args> void va_remove(T &a1, Args &&...args)
    {
        _remove(a1);
        va_remove(args...);
    }

    void _add(flxDevice &op)
    {
        _add(&op);
    }

    void _add(flxDevice *op)
    {
        if (op != nullptr)
            _devicesToLog.push_back(op);
    }

    void _remove(flxDevice &op)
    {
        _remove(&op);
    }

    void _remove(flxDevice *op)
    {
        if (op != nullptr)
            _devicesToLog.remove(op);
    }

    flxZigBeeDigi *_pZigBee;
};

#endif // FLX_ZIGBEE_ENABLED
