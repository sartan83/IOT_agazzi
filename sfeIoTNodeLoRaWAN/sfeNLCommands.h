/*
 *---------------------------------------------------------------------------------
 *
 * Copyright (c) 2024-2025, SparkFun Electronics Inc.
 *
 * SPDX-License-Identifier: MIT
 *
 *---------------------------------------------------------------------------------
 */
#pragma once

#include "sfeIoTNodeLoRaWAN.h"
#include <ArduinoJson.h>
#include <Flux/flxCoreLog.h>

#include <Flux/flxPlatform.h>
#include <Flux/flxSerialField.h>
#include <Flux/flxUtils.h>
#include <time.h>

class sfeNLCommands
{
    typedef bool (sfeNLCommands::*commandCB_t)(sfeIoTNodeLoRaWAN *);
    typedef std::map<std::string, commandCB_t> commandMap_t;

    //---------------------------------------------------------------------
    // Command Callbacks
    //---------------------------------------------------------------------

    //---------------------------------------------------------------------
    bool resetDevice(sfeIoTNodeLoRaWAN *theApp)
    {
        if (!theApp)
            return false;

        theApp->_sysSystem.resetDevicePrompt();

        // should never get here
        return true;
    }
    //---------------------------------------------------------------------
    bool resetDeviceForced(sfeIoTNodeLoRaWAN *theApp)
    {
        if (!theApp)
            return false;

        theApp->_sysSystem.resetDevice();

        return true;
    }
    //---------------------------------------------------------------------
    bool clearDeviceSettings(sfeIoTNodeLoRaWAN *theApp)
    {
        if (!theApp)
            return false;

        // Need to prompt for an a-okay ...
        Serial.printf("\n\rClear Device Saved Settings? [Y/n]? ");
        uint8_t selected = theApp->_serialSettings.getMenuSelectionYN();
        flxLog_N("");

        if (selected != 'y' || selected == kReadBufferTimeoutExpired || selected == kReadBufferExit)
        {
            flxLog_I(F("Aborting..."));
            return false;
        }
        return clearDeviceSettingsForced(theApp);

        return true;
    }

    //---------------------------------------------------------------------
    bool clearDeviceSettingsForced(sfeIoTNodeLoRaWAN *theApp)
    {
        if (!theApp)
            return false;

        theApp->_sysStorage.resetStorage();
        flxLog_I(F("Settings Cleared"));

        return true;
    }
    // //---------------------------------------------------------------------
    bool restartDevice(sfeIoTNodeLoRaWAN *theApp)
    {
        if (theApp)
            theApp->_sysSystem.restartDevicePrompt();

        return true;
    }
    //---------------------------------------------------------------------
    bool restartDeviceForced(sfeIoTNodeLoRaWAN *theApp)
    {

        if (theApp)
            theApp->_sysSystem.restartDevice();

        return true;
    }
    //---------------------------------------------------------------------
    bool aboutDevice(sfeIoTNodeLoRaWAN *theApp)
    {
        if (theApp)
            theApp->displayAppAbout();
        return true;
    }
    //---------------------------------------------------------------------
    bool helpDevice(sfeIoTNodeLoRaWAN *theApp)
    {
        flxLog_N(F("Available Commands:"));
        for (auto it : _commandMap)
            flxLog_N(F("   !%s"), it.first.c_str());

        return true;
    }
    //---------------------------------------------------------------------
    ///
    /// @brief Reads JSON from the serial console - uses as input into the settings system
    ///
    /// @param theApp Pointer to the DataLogger App
    /// @retval bool indicates success (true) or failure (!true)
    ///
    bool loadJSONSettings(sfeIoTNodeLoRaWAN *theApp)
    {
        if (!theApp)
            return false;

        // Create a JSON prefs serial object and read in the settings
        flxStorageJSONPrefSerial prefsSerial(flxSettings.fallbackBuffer() > 0 ? flxSettings.fallbackBuffer() : 2000);

        // restore the settings from serial
        bool status = flxSettings.restoreObjectFromStorage(&flux, &prefsSerial);
        if (!status)
            return false;

        flxLog_I_(F("Settings restored from serial..."));

        // now save the new settings in primary storage
        status = flxSettings.save(&flux, true);
        if (status)
            flxLog_N(F("saved locally"));

        // return status;
        return true;
    }
    //---------------------------------------------------------------------
    ///
    /// @brief Saves the current system to preferences/Settings
    ///
    /// @param theApp Pointer to the DataLogger App
    /// @retval bool indicates success (true) or failure (!true)
    ///
    bool saveSettings(sfeIoTNodeLoRaWAN *theApp)
    {
        if (!theApp)
            return false;

        // Just call save
        bool status = flxSettings.save(&flux);
        if (status)
            flxLog_I(F("Saving System Settings."));
        else
            flxLog_E(F("Error saving settings"));

        return status;
    }
    //---------------------------------------------------------------------
    ///
    /// @brief Dumps out the current heap size/stats
    ///
    /// @param theApp Pointer to the DataLogger App
    /// @retval bool indicates success (true) or failure (!true)
    ///
    bool heapStatus(sfeIoTNodeLoRaWAN *theApp)
    {

        // just dump out the current heap
        flxLog_I("System Heap - Total: %dB Free: %dB (%.1f%%)", flxPlatform::heap_size(), flxPlatform::heap_free(),
                 (float)flxPlatform::heap_free() / (float)flxPlatform::heap_size() * 100.);

        return true;
    }

    //---------------------------------------------------------------------
    ///
    /// @brief Dumps out the current logging rate metric
    ///
    /// @param theApp Pointer to the DataLogger App
    /// @retval bool indicates success (true) or failure (!true)
    ///
    bool logRateStats(sfeIoTNodeLoRaWAN *theApp)
    {
        if (!theApp)
            return false;

        // Run rate metric
        flxLog_N_(F("Logging Rate - Set Interval: %u (ms)  Measured: "), theApp->_timer.interval());
        if (!theApp->_logger.enabledLogRate())
            flxLog_N("%s", "<disabled>");
        else
            flxLog_N("%.2f (ms)", theApp->_logger.getLogRate());

        return true;
    }

    //---------------------------------------------------------------------
    ///
    /// @brief Toggles the state of current logging rate metric
    ///
    /// @param theApp Pointer to the DataLogger App
    /// @retval bool indicates success (true) or failure (!true)
    ///
    bool logRateToggle(sfeIoTNodeLoRaWAN *theApp)
    {
        if (!theApp)
            return false;

        theApp->_logger.logRateMetric = !theApp->_logger.logRateMetric();
        // Run rate metric
        flxLog_N(F("Logging Rate Metric %s"), theApp->_logger.enabledLogRate() ? "Enabled" : "Disabled");

        return true;
    }

    //---------------------------------------------------------------------
    ///
    /// @brief Dumps out the current sd card stats
    ///
    /// @param theApp Pointer to the DataLogger App
    /// @retval bool indicates success (true) or failure (!true)
    ///
    bool sdCardStats(sfeIoTNodeLoRaWAN *theApp)
    {
        if (!theApp)
            return false;

        if (theApp->_theSDCard.enabled())
        {
            char szSize[32];
            char szCap[32];
            char szAvail[32];

            uint64_t sd_size = theApp->_theSDCard.size();
            uint64_t sd_total = theApp->_theSDCard.total();

            flx_utils::formatByteString(sd_size, 2, szSize, sizeof(szSize));
            flx_utils::formatByteString(sd_total, 2, szCap, sizeof(szCap));

            flxLog_I_("SD Card - Type: %s Size: %s Capacity: %s ", theApp->_theSDCard.type(), szSize, szCap);

            flxLog_N_("...");
            flxSerial.flush();
            // This call can take some time .. .so
            uint64_t sd_used = theApp->_theSDCard.used();
            flx_utils::formatByteString(sd_total - sd_used, 2, szAvail, sizeof(szAvail));
            flxLog_N("Free: %s (%.1f%%)", szAvail, 100. - (sd_used / (float)sd_total * 100.));
        }
        else
            flxLog_I(F("SD card not available"));

        return true;
    }

    //---------------------------------------------------------------------
    ///
    /// @brief Lists loaded devices
    ///
    /// @param theApp Pointer to the DataLogger App
    /// @retval bool indicates success (true) or failure (!true)
    ///
    bool listLoadedDevices(sfeIoTNodeLoRaWAN *theApp)
    {
        if (!theApp)
            return false;

        // connected devices...
        flxDeviceContainer myDevices = flux.connectedDevices();
        flxLog_I(F("Connected Devices [%d]:"), myDevices.size());

        // Loop over the device list - note that it is iterable.
        for (auto device : myDevices)
        {
            flxLog_N_(F("    %-20s  - %s  {"), device->name(), device->description());
            if (device->getKind() == flxDeviceKindI2C)
                flxLog_N("%s x%x}", "qwiic", device->address());
            else
                flxLog_N("%s p%u}", "SPI", device->address());
        }

        return true;
    }
    //---------------------------------------------------------------------
    ///
    /// @brief outputs current time
    ///
    /// @param theApp Pointer to the DataLogger App
    /// @retval bool indicates success (true) or failure (!true)
    ///
    bool outputSystemTime(sfeIoTNodeLoRaWAN *theApp)
    {
        if (!theApp)
            return false;

        char szBuffer[64];
        memset(szBuffer, '\0', sizeof(szBuffer));
        time_t t_now;
        time(&t_now);

        flx_utils::timestampISO8601(t_now, szBuffer, sizeof(szBuffer), true);

        flxLog_I("%s", szBuffer);

        return true;
    }

    //---------------------------------------------------------------------
    ///
    /// @brief outputs uptime
    ///
    /// @param theApp Pointer to the DataLogger App
    /// @retval bool indicates success (true) or failure (!true)
    ///
    bool outputUpTime(sfeIoTNodeLoRaWAN *theApp)
    {
        if (!theApp)
            return false;

        // uptime
        uint32_t days, hours, minutes, secs, mills;

        flx_utils::uptime(days, hours, minutes, secs, mills);

        flxLog_I("Uptime: %u days, %02u:%02u:%02u.%u", days, hours, minutes, secs, mills);

        return true;
    }
    //---------------------------------------------------------------------
    ///
    /// @brief log an observation now!
    ///
    /// @param theApp Pointer to the DataLogger App
    /// @retval bool indicates success (true) or failure (!true)
    ///
    bool logObservationNow(sfeIoTNodeLoRaWAN *theApp)
    {
        // send an event to trigger the log operation
        flxSendEvent(flxEvent::kOnLogObservation);

        return true;
    }

    //---------------------------------------------------------------------
    ///
    /// @brief output the firmware version
    ///
    /// @param theApp Pointer to the DataLogger App
    /// @retval bool indicates success (true) or failure (!true)
    ///
    bool printVersion(sfeIoTNodeLoRaWAN *theApp)
    {

        char szBuffer[128];
        flux.versionString(szBuffer, sizeof(szBuffer), true);

        flxLog_I("%s   %s", flux.name(), flux.description());
        flxLog_I("Version: %s\n\r", szBuffer);

        return true;
    }

    //---------------------------------------------------------------------
    ///
    /// @brief output the device ID
    ///
    /// @param theApp Pointer to the DataLogger App
    /// @retval bool indicates success (true) or failure (!true)
    ///
    bool printDeviceID(sfeIoTNodeLoRaWAN *theApp)
    {

        flxLog_I("Device ID: %s", flux.deviceId());

        return true;
    }
    //---------------------------------------------------------------------
    ///
    /// @brief Toggle verbose output
    ///
    /// @param theApp Pointer to the DataLogger App
    /// @retval bool indicates success (true) or failure (!true)
    ///
    bool toggleVerboseOutput(sfeIoTNodeLoRaWAN *theApp)
    {

        if (theApp)
            theApp->set_verbose(!theApp->get_verbose());
        flxLog_I("Verbose Output %s", theApp->get_verbose() ? "Enabled" : "Disabled");

        return true;
    }
    //---------------------------------------------------------------------
    ///
    /// @brief output lora status/stats
    ///
    /// @param theApp Pointer to the DataLogger App
    /// @retval bool indicates success (true) or failure (!true)
    ///
    bool loraStatus(sfeIoTNodeLoRaWAN *theApp)
    {

        if (!theApp)
            return false;
        flxLog_I("LoRaWAN Status: '%s'", theApp->_loraWANConnection.isConnected() ? "Connected" : "Disconnected");
        flxLog_I("Device EUI: %s", theApp->_loraWANConnection.deviceEUI());
        flxLog_I("Application EUI: %s", theApp->_loraWANConnection.appEUI().c_str());
        flxLog_I("Operating Class: '%s'",
                 theApp->_loraWANConnection.kLoRaWANClasses[theApp->_loraWANConnection.loraWANClass()]);
        flxLog_I("Operating Region: '%s'", theApp->_loraWANConnection.getRegionName());
        return true;
    }

#if FLX_ZIGBEE_ENABLED
    //---------------------------------------------------------------------
    bool zigbeeStatus(sfeIoTNodeLoRaWAN *theApp)
    {
        if (!theApp)
            return false;

        flxLog_I("Radio Transport: '%s'", theApp->kRadioTransportNames[theApp->_radioTransport]);
        flxLog_I("ZigBee Status: '%s' (AI=0x%02X: %s)",
                 theApp->_zigbeeConnection.isConnected() ? "Joined" : "Disconnected",
                 theApp->_zigbeeConnection.lastAssociationStatus(),
                 flxXBee3::associationStatusToString(theApp->_zigbeeConnection.lastAssociationStatus()));
        flxLog_I("IEEE 64-bit Address: %s", theApp->_zigbeeConnection.deviceAddress64());
        flxLog_I("PAN ID: %s", theApp->_zigbeeConnection.panID().c_str());
        flxLog_I("Channel Mask: %s", theApp->_zigbeeConnection.channelMask().c_str());
        flxLog_I("Node Identifier: %s", theApp->_zigbeeConnection.nodeIdentifier().c_str());
        flxLog_I("Destination Address: %s (%s)", theApp->_zigbeeConnection.destAddress().c_str(),
                 theApp->_zigbeeConnection.broadcastMode() ? "Broadcast" : "Unicast");
        flxLog_I("Encryption: %s", theApp->_zigbeeConnection.encryptionEnabled() ? "Enabled" : "Disabled");
        flxLog_I("Shared UART with LoRaWAN: %s", flxZigBeeDigi::sharesLoRaWANSerial() ? "Yes (Serial1)" : "No");
        return true;
    }

    //---------------------------------------------------------------------
    bool zigbeeSetPanID(sfeIoTNodeLoRaWAN *theApp)
    {
        if (!theApp)
            return false;

        flxSerialField editor;
        std::string val = theApp->_zigbeeConnection.panID();
        Serial.printf("Enter ZigBee PAN ID (hex, 0 = join any): ");
        if (!editor.editFieldString(val))
            return false;
        flxLog_N("");

        val = flx_utils::strtrim(val);
        uint64_t parsed = 0;
        if (!flxXBee3::parseHexUInt64(val.c_str(), parsed))
        {
            flxLog_E(F("Invalid hex PAN ID: `%s`"), val.c_str());
            return false;
        }
        theApp->_zigbeeConnection.panID = val;
        flxLog_I("ZigBee PAN ID set to %s (save/restart to apply)", val.c_str());
        return true;
    }

    //---------------------------------------------------------------------
    bool zigbeeSetChannelMask(sfeIoTNodeLoRaWAN *theApp)
    {
        if (!theApp)
            return false;

        flxSerialField editor;
        std::string val = theApp->_zigbeeConnection.channelMask();
        Serial.printf("Enter ZigBee Channel Mask (16-bit hex, e.g. 7FFF): ");
        if (!editor.editFieldString(val))
            return false;
        flxLog_N("");

        val = flx_utils::strtrim(val);
        uint16_t parsed = 0;
        if (!flxXBee3::parseHexUInt16(val.c_str(), parsed))
        {
            flxLog_E(F("Invalid 16-bit hex Channel Mask: `%s`"), val.c_str());
            return false;
        }
        theApp->_zigbeeConnection.channelMask = val;
        flxLog_I("ZigBee Channel Mask set to %s (save/restart to apply)", val.c_str());
        return true;
    }

    //---------------------------------------------------------------------
    bool zigbeeSetDestAddress(sfeIoTNodeLoRaWAN *theApp)
    {
        if (!theApp)
            return false;

        flxSerialField editor;
        std::string val = theApp->_zigbeeConnection.destAddress();
        Serial.printf("Enter 64-bit Destination Address (hex, 0000000000000000=Coordinator, 000000000000FFFF=Broadcast): ");
        if (!editor.editFieldString(val))
            return false;
        flxLog_N("");

        val = flx_utils::strtrim(val);
        if (val == "coordinator")
            val = "0000000000000000";
        else if (val == "broadcast")
            val = "000000000000FFFF";

        uint64_t parsed = 0;
        if (!flxXBee3::parseHexUInt64(val.c_str(), parsed))
        {
            flxLog_E(F("Invalid 64-bit hex address: `%s`"), val.c_str());
            return false;
        }
        theApp->_zigbeeConnection.destAddress = val;
        theApp->_zigbeeConnection.broadcastMode = (parsed == flxXBee3::kBroadcastAddr64);
        flxLog_I("ZigBee Destination Address set to %s", val.c_str());
        return true;
    }

    //---------------------------------------------------------------------
    bool zigbeeSetKeys(sfeIoTNodeLoRaWAN *theApp)
    {
        if (!theApp)
            return false;

        flxSerialField editor;
        std::string nwkKey;
        Serial.printf("Enter 128-bit Network Key (32 hex chars, empty to skip): ");
        if (editor.editFieldString(nwkKey))
        {
            flxLog_N("");
            nwkKey = flx_utils::strtrim(nwkKey);
            if (!nwkKey.empty())
            {
                uint8_t tmp[16];
                if (flxXBee3::parseHexString(nwkKey.c_str(), tmp, sizeof(tmp)) > 0)
                {
                    theApp->_zigbeeConnection.networkKey = nwkKey;
                    flxLog_I(F("ZigBee Network Key updated"));
                }
                else
                    flxLog_E(F("Invalid Network Key hex format"));
            }
        }

        std::string lnkKey;
        Serial.printf("Enter 128-bit Link Key (32 hex chars, empty to skip): ");
        if (editor.editFieldString(lnkKey))
        {
            flxLog_N("");
            lnkKey = flx_utils::strtrim(lnkKey);
            if (!lnkKey.empty())
            {
                uint8_t tmp[16];
                if (flxXBee3::parseHexString(lnkKey.c_str(), tmp, sizeof(tmp)) > 0)
                {
                    theApp->_zigbeeConnection.linkKey = lnkKey;
                    flxLog_I(F("ZigBee Link Key updated"));
                }
                else
                    flxLog_E(F("Invalid Link Key hex format"));
            }
        }
        return true;
    }

    //---------------------------------------------------------------------
    bool selectRadioTransport(sfeIoTNodeLoRaWAN *theApp)
    {
        if (!theApp)
            return false;

        flxLog_I("Current Radio Transport: '%s'", theApp->kRadioTransportNames[theApp->_radioTransport]);
        flxSerialField editor;
        std::string val;
        Serial.printf("Select transport [lorawan / zigbee / both] (empty to keep): ");
        if (!editor.editFieldString(val))
            return false;
        flxLog_N("");

        val = flx_utils::strtrim(val);
        if (val.empty())
            return true;

        if (val == "lorawan" || val == "0")
            theApp->radioTransport = sfeIoTNodeLoRaWAN::kAppTransportLoRaWAN;
        else if (val == "zigbee" || val == "1")
            theApp->radioTransport = sfeIoTNodeLoRaWAN::kAppTransportZigBee;
        else if (val == "both" || val == "2")
            theApp->radioTransport = sfeIoTNodeLoRaWAN::kAppTransportBoth;
        else
        {
            flxLog_E(F("Unknown transport: `%s` (use lorawan, zigbee, or both)"), val.c_str());
            return false;
        }

        flxSettings.save(theApp, true);
        flxLog_I("Radio Transport set to '%s'", theApp->kRadioTransportNames[theApp->_radioTransport]);
        return true;
    }
#endif

    //---------------------------------------------------------------------
    // our command map - command name to callback method
    commandMap_t _commandMap = {
        {"reset-device", &sfeNLCommands::resetDevice},
        {"reset-device-forced", &sfeNLCommands::resetDeviceForced},
        {"clear-settings", &sfeNLCommands::clearDeviceSettings},
        {"clear-settings-forced", &sfeNLCommands::clearDeviceSettingsForced},
        {"restart", &sfeNLCommands::restartDevice},
        {"restart-forced", &sfeNLCommands::restartDeviceForced},
        {"json-settings", &sfeNLCommands::loadJSONSettings},
        {"log-rate", &sfeNLCommands::logRateStats},
        {"log-rate-toggle", &sfeNLCommands::logRateToggle},
        {"log-now", &sfeNLCommands::logObservationNow},
        {"sdcard", &sfeNLCommands::sdCardStats},
        {"devices", &sfeNLCommands::listLoadedDevices},
        {"save-settings", &sfeNLCommands::saveSettings},
        {"heap", &sfeNLCommands::heapStatus},
        {"systime", &sfeNLCommands::outputSystemTime},
        {"uptime", &sfeNLCommands::outputUpTime},
        {"verbose", &sfeNLCommands::toggleVerboseOutput},
        {"lora-status", &sfeNLCommands::loraStatus},
#if FLX_ZIGBEE_ENABLED
        {"zigbee-status", &sfeNLCommands::zigbeeStatus},
        {"zigbee-pan", &sfeNLCommands::zigbeeSetPanID},
        {"zigbee-channel", &sfeNLCommands::zigbeeSetChannelMask},
        {"zigbee-dest", &sfeNLCommands::zigbeeSetDestAddress},
        {"zigbee-keys", &sfeNLCommands::zigbeeSetKeys},
        {"transport", &sfeNLCommands::selectRadioTransport},
#endif
        {"device-id", &sfeNLCommands::printDeviceID},
        {"version", &sfeNLCommands::printVersion},
        {"about", &sfeNLCommands::aboutDevice},
        {"help", &sfeNLCommands::helpDevice},
    };

  public:
    bool processCommand(sfeIoTNodeLoRaWAN *theApp)
    {
        // The data editor we're using - serial field
        flxSerialField theDataEditor;
        std::string sBuffer;
        bool status = theDataEditor.editFieldString(sBuffer);

        flxLog_N(""); // need to output a CR

        if (!status)
            return false;

        // cleanup string
        sBuffer = flx_utils::strtrim(sBuffer);

        // Find our command
        commandMap_t::iterator it = _commandMap.find(sBuffer);
        if (it != _commandMap.end())
            status = (this->*(it->second))(theApp);
        else
        {
            flxLog_N(F("Unknown Command: `%s`"), sBuffer.c_str());
            status = false;
        }
        flxLog_N("");
        return status;
    }
};
