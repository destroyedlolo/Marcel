mod_RFXtrx
===

Control devices through [RFXCom](http://www.rfxcom.com/en_GB) transceivers (**RFXtrx**).<br>
For the moment, only **RTS** shutters (Somfy's RFY protocol) are supported.

You can help improve Marcel's support for other devices by :
- providing a patch request to add missing devices in Marcel's code
- providing devices you want to be added

# Table of contents

- [Configuration](#configuration)
    + [Section *RFXtrx=](#section-rfxtrx)
    + [Section *RTSCmd=](#section-rtscmd)
- [Usage](#usage)
    + [Accepted commands](#accepted-commands)
    + [Error condition](#error-condition)
    + [Lua](#lua)
- [Migration from V8](#migration-from-v8)
- [Build dependencies](#build-dependencies)

# Configuration

## Section *RFXtrx=

Describe a transceiver. Several transceivers can be used at the same time (i.e. a 433 MHz and a 868 MHz one) :
each of them needs its own section with a unique name.

* **RFXtrx_Port=** "serial" port where the RFXtrx is plugged on (mandatory)
* **Disabled** start this transceiver disabled : commands targeting it are ignored
* **DoNotSimulate** disables this transceiver when running in simulation mode
* **desc=**, **ecom=**, **group=** D2 documentation

> [!IMPORTANT]  
> The only reliable way to access a device is to use `by-id` or `by-path` mapping.
> `/dev/ttyUSB??` depends on plugged devices and the order they are discovered. Consequently, a device can't be associated to a ttyUSB port in a predicted way.

The transceiver is initialised when Marcel starts. If it fails (not plugged, not responding within 10 seconds, ...),
the transceiver is disabled and its section is set in error.

## Section *RTSCmd=

Control an RTS shutter.

* **ID=** number identifying the device (mandatory). Decimal or hexadecimal (`0x` prefix), up to 32 bits.
* **Topic=** topic to send control commands to (mandatory)
* **Timeout=** Maximum duration of waiting for the transceiver's acknowledge, in seconds (`5` by default). See [Timeouts](../README.md#timeouts).
* **RFXtrx=** transceiver to use. Can be omitted if only one transceiver is defined.
* **Func=** acceptance function (needs **mod_Lua**).<br>
Arguments :
	* section's name
	* topic
	* received command

	Returns :
	* `true` : the command is sent
	* `false` or nothing : the command is cancelled

	In case of error in the function, the command is sent anyway.
* **Disabled** start this section disabled
* **DoNotSimulate** disables this section when running in simulation mode
* **desc=**, **ecom=**, **group=** D2 documentation

> [!NOTE]
> Section names can only contain `A-Z a-z 0-9 _ . -`, accented letters (UTF-8) and single spaces (no word may start with `-`).

# Usage

## Accepted commands

- **Stop** or **My** : stop a shutter in motion or ask it to move to its *my* preset position.
- **Up** : open a shutter
- **Down** : close a shutter
- **Program** : associate a shutter with the corresponding address (hardly tested)

An unknown command is logged but doesn't set the section in error.

## Error condition

An error condition is associated with each section, individually.
It is raised by a technical issue (transceiver unavailable, no acknowledge within 5 seconds, ...)
and is cleared as soon as an attempt succeeds.

## Lua

Both sections expose shared methods and **inError()** : `RTSCmd:inError()`, `RFXtrx:inError()`.

`getCustomFigures()` returns :
- for **RTSCmd** : `DeviceID`, `DeviceID Hexa`, `Topic`, `RFXtrx`, `Error state`
- for **RFXtrx** : `Port`, `Ready`, `Error state`

# Migration from V8

V8's global `RFXtrx_Port=` directive is still accepted : it creates an implicit transceiver named **RFXtrx**
(a warning is logged at startup). To migrate, move it in a section :

```
*RFXtrx=MyRFXtrx
	RFXtrx_Port=/dev/serial/by-id/usb-RFXCOM_RFXtrx433_XXXXXXX-XXXX-port0
```

Existing **RTSCmd** sections don't need to be changed as long as there is only one transceiver.

# Build dependencies

None.
