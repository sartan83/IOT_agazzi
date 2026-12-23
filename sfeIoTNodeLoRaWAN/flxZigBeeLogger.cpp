/*
 *---------------------------------------------------------------------------------
 *
 * Copyright (c) 2024-2026, SparkFun Electronics Inc.
 *
 * SPDX-License-Identifier: MIT
 *
 *---------------------------------------------------------------------------------
 */

#include "flxZigBeeLogger.h"

#if FLX_ZIGBEE_ENABLED

#include <Flux/flxDeviceValueTypes.h>

flxZigBeeLogger::flxZigBeeLogger() : _pZigBee{nullptr}
{
    setName("ZigBee Logger", "Output data to the ZigBee network");
    _devicesToLog.setName("Device Objects");
    flux_add(this);
}

void flxZigBeeLogger::logObservation(void)
{
    if (!_pZigBee || !_pZigBee->isConnected())
        return;

    for (auto pDevice : _devicesToLog)
    {
        pDevice->execute();

        bool status = false;
        for (auto param : pDevice->getOutputParameters())
        {
            if (!param->enabled() || param->valueType() == kParamValueNone)
                continue;

            if ((param->flags() & kParameterOutFlagArray) == kParameterOutFlagArray)
            {
                flxParameterOutArray *pArray = (flxParameterOutArray *)param->accessor();
                switch (pArray->valueType())
                {
                case kParamValueLocation: {
                    flxDataArrayFloat *parrData = (flxDataArrayFloat *)pArray->get();
                    if (parrData->size() != 2)
                    {
                        flxLog_W("Location array size is not 2. Size: %d", parrData->size());
                        continue;
                    }

                    float *pfData = parrData->get();
                    float tmparr[2] = {pfData[0], pfData[1]};

                    if (flxIsLoggingVerbose())
                    {
                        flxLog_V_("ZigBee Packing [%s::%s]  Type: Location  Value ID: 0x%02X Value: (%f,%f) ",
                                  pDevice->name(), param->name(), pArray->valueType(), tmparr[0], tmparr[1]);
                    }

                    // 9 bytes (1 tag + 8 bytes) easily fits in the 84-byte ZigBee payload;
                    // checkBuffer() automatically flushes first if the remaining space is < 9 bytes.
                    status = _pZigBee->sendData(pArray->valueType(), tmparr);
                    break;
                }
                default:
                    flxLog_V("Array parameters not supported by ZigBee driver. Parameter: %s", param->name());
                    break;
                }
                continue;
            }

            flxParameterOutScalar *pScalar = (flxParameterOutScalar *)param->accessor();

            if (flxIsLoggingVerbose())
            {
                flxLog_V_("ZigBee Packing [%s::%s]  Type: %s  Value ID: 0x%02X Value: ", pDevice->name(), param->name(),
                          flxGetTypeName(param->type()), pScalar->valueType());
            }

            switch (param->type())
            {
            case flxTypeBool:
                status = _pZigBee->sendData(pScalar->valueType(), pScalar->getBool());
                break;
            case flxTypeUInt8:
                status = _pZigBee->sendData(pScalar->valueType(), pScalar->getUInt8());
                break;
            case flxTypeInt8:
                status = _pZigBee->sendData(pScalar->valueType(), pScalar->getInt8());
                break;
            case flxTypeUInt16:
                status = _pZigBee->sendData(pScalar->valueType(), pScalar->getUInt16());
                break;
            case flxTypeInt16:
                status = _pZigBee->sendData(pScalar->valueType(), pScalar->getInt16());
                break;
            case flxTypeUInt32:
                status = _pZigBee->sendData(pScalar->valueType(), pScalar->getUInt32());
                break;
            case flxTypeInt32:
                status = _pZigBee->sendData(pScalar->valueType(), pScalar->getInt32());
                break;
            case flxTypeFloat:
            case flxTypeDouble:
                status = _pZigBee->sendData(pScalar->valueType(), pScalar->getFloat());
                break;
            default:
                break;
            }

            if (!status)
                flxLog_W(F("ZigBee send failed for parameter: %s"), pScalar->name());
        }
    }

    _pZigBee->flushBuffer();
}

#endif // FLX_ZIGBEE_ENABLED
