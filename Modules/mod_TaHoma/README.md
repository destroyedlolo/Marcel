mod_TaHoma
===

Bridge your **TaHoma Switch** (or derivated) with **MQTT** using a very low footprint.

**TaHoma** enhances your local automation by supporting a broad range of local devices, including **RTS**, **IO-homecontrol**, **Zigbee**, and soon **Matter** or **KNX**.  
However, as this setup relies solely on the local API. Cloud-based feature, such as Cloud-to-Cloud connectivity (like Somfy Protect), TaHoma-managed scenarios, and more - will not be
accessible.

# Table of contents

# Table of contents

- [Status of this module](#status-of-this-module)
- [Setup](#setup)
    + [Enable the TaHoma local API](#enable-the-tahoma-local-api)
    + [discover your box](#discover-your-box)
    + [discover your devices](#discover-your-devices)
- [Configuration](#configuration)
    + [Accepted global directives](#accepted-global-directives)
    + [Section TaHoma=](#section-tahoma)
        * [Subsection Expect= : listening TaHoma's events](#subsection-expect--listening-tahomas-events)
    + [Section *Command=](#section-command)
    + [Section *Probe=](#section-probe)
        * [Subsection State=](#subsection-state)
- [Usage](#usage)
- [Build dependencies](#build-dependencies)

# Status of this module

> [!CAUTION]
> We launched this module into production due to user demand, but it remains a work in progress.

# Setup

Use **[TaHomaCtl](https://github.com/destroyedlolo/TaHomaCtl)** companion as per the following procedure :

### Enable the TaHoma local API

You need the TaHoma's developer mode activated : follow [Overkiz's intruction](https://github.com/Somfy-Developer/Somfy-TaHoma-Developer-Mode).

### discover your box

```bash
$ ./TaHomaCtl -vU
*W* SSL chaine not enforced (unsafe mode)
TaHomaCtl > scan_TaHoma
*I* Service 'gateway-xxxx-xxxx-xxxx' of type '_kizboxdev._tcp' in domain 'local':
TaHomaCtl > status
*I* Connection :
        Tahoma's host : gateway-xxxx-xxxx-xxxx.local
        Tahoma's IP : 192.168.0.30
        Tahoma's port : 8443
        Token : set
        SSL chaine : not checked (unsafe)
*I* 0 Stored device
```

### discover your devices

```
TaHomaCtl > scan_Devices 
*I* 15 devices
TaHomaCtl > Device
test_air : zigbee://xxxx-xxxx-xxxx/58849/1#1
test_air : zigbee://xxxx-xxxx-xxxx/58849/1#2
test_air : zigbee://xxxx-xxxx-xxxx/58849/3
test_air : zigbee://xxxx-xxxx-xxxx/58849/1#4
Deco : io://xxxx-xxxx-xxxx/5335270
Porte_Chat : rts://xxxx-xxxx-xxxx/16774417
IO_(10069463) : io://xxxx-xxxx-xxxx/10069463
test_air : zigbee://xxxx-xxxx-xxxx/58849/0
ZIGBEE_(0/0) : zigbee://xxxx-xxxx-xxxx/0/0
Boiboite : internal://xxxx-xxxx-xxxx/pod/0
INTERNAL_(wifi/0) : internal://xxxx-xxxx-xxxx/wifi/0
test_air : zigbee://xxxx-xxxx-xxxx/58849/1#3
ZIGBEE_(0/242) : zigbee://xxxx-xxxx-xxxx/0/242
ZIGBEE_(0/1) : zigbee://xxxx-xxxx-xxxx/0/1
ZIGBEE_(65535) : zigbee://xxxx-xxxx-xxxx/65535
```
and for each of them, the states you can retrieve and the command you can send :
```
TaHomaCtl > Device io://xxxx-xxxx-xxxx/5335270
Deco : io://xxxx-xxxx-xxxx/5335270
	Commands
		toggle (0 arg)
		resetLockLevels (0 arg)
		advancedRefresh (1 arg)
		setConfigState (1 arg)
		unpairAllOneWayControllers (0 arg)
		onWithTimer (1 arg)
		wink (1 arg)
		addLockLevel (1 arg)
		removeLockLevel (1 arg)
		setOnOff (1 arg)
		off (0 arg)
		on (0 arg)
		setName (1 arg)
		identify (0 arg)
		getName (0 arg)
		delayedStopIdentify (1 arg)
		pairOneWayController (1 arg)
		startIdentify (0 arg)
		stopIdentify (0 arg)
		unpairOneWayController (1 arg)
	States
		core:OnOffState
		io:PriorityLockOriginatorState
		io:PriorityLockLevelState
		core:PriorityLockTimerState
		core:RSSILevelState
		core:DiscreteRSSILevelState
		core:NameState
		core:CommandLockLevelsState
		core:StatusState
```
Then, you can configure mod_TaHoma as explained bellow.

# Configuration
### Accepted global directives

None

## Section TaHoma=

Describe your gateway as discovered above.

> [!NOTE]
> Marcel can manage multiple TaHoma devices simultaneously, each defined in a separate section.
> The only requirement is to assign a unique identifier to each device (specified in the `TaHoma=` parameter).

* **TaHoma_host=** TaHoma hostname
* **TaHoma_address=** TaHoma IP address
* **TaHoma_port=** TaHoma port (`8443` by default)
* **TaHoma_token=** Application token as provided by the mobile application

> [!TIP]
> You can specifile in which file the token is stored using a '@' as first character :  
> `TaHoma_token @/path/to/file`

* **DontVerifySSL** SSL chain enforcement is not required.
In other words, you don't need to add Overkiz's root certificate to your repository.

* **Sample=** Delay (in seconds) between asking for events.
* **Timeout=** Maximum duration of an API call, in seconds (`30` by default). See [Timeouts](../README.md#timeouts).

* **TaHoma_maxAttempts=** Number of connection attempts before giving up (`10` by default, `0` : never give up).

> [!NOTE]
> If the TaHoma can't be reached (network error, HTTP error, events listener lost after a reboot of the box, ...),
> Marcel tries to reconnect **every minute**. After **TaHoma_maxAttempts=** failed attempts, the section is set in error and
> events are not received anymore (other sections, including this TaHoma's probes and commands, keep running).
> Restart Marcel once the TaHoma is back.

### Subsection **Expect= : listening TaHoma's events

TaHoma notifies users about changes or the delivery of figures through **events**, which is far more efficient
than polling for probe figures (as explained later). The Expect= subsections allow you to specify the type of events
you are interested in.

* **expect_Event=** the event's kind your looking for (i.e : `DeviceStateChangedEvent`)
* **expect_deviceURL=** URL of the device (`zigbee://xxxx-xxxx-xxxx/58849/1#2`)
* **expect_state=** state to consider (`core:RelativeHumidityState`)
* **expect_value=** value to consider (optional, if not provided, any value is accepted)

When an event matches the criteria described above, an MQTT message is issued.

* **expect_Topic=** Topic to publish to
* **expect_forcePayload=** force the payload to publish to the provided value (optional, if not provided, the `value` of the event is published)
* **expect_Retained** A retained message
* **expect_QoS=** QoS of the message (`0`, `1` or `2`, `0` by default)

> [!IMPORTANT]
> Whatever the kind exposed by the TaHoma, the figure is published as a string using `json_object_to_json_string()`.

* **expect_Disabled** this expectation is initially disabled
* **expect_DoNotSimulate** this expection is ignored when Marcel is running in "Simulate" mode

## Section *Command=

The **Command** section lets you control devices connected to your TaHoma, such as operating an actuator.

* **url=** Device's URL
* **TaHoma=** Gateway it belongs to
* **Command=** TaHoma command to apply
* **Topic=** MQTT topic to listen too. The payload will be send as argument.<br>
For security reasons, payloads containing `"`, `\` or control characters are rejected.
* **Func=** Acceptance function (**mod_Lua** needed).
* **Timeout=** Maximum duration of the command's API call, in seconds (`30` by default). See [Timeouts](../README.md#timeouts).

Arguments :

	* Section id
 	* Topic
  	* Topic payload

Return :

	* `true` : the command is sent, with the payload as argument
 	* `false` or nothing : the request is rejected, no command sent
<!--  	* *string* send the command with *string* as argument  -->

	In case of error in the function, the command is sent anyway.

> [!NOTE]
> As the time of writing, the TaHoma accepts and ignore unexpected argument. This may changes and Lua function will be used to
> ensure zero argument if needed).

## Section *Probe=

The **Probe** section is used to retrieve state values by polling the TaHoma local API.

* **url=** Device's URL
* **TaHoma=** Gateway it belongs to
* **Sample=** Delay between samples (`-1` : Query once upon startup)
* **Timeout=** Maximum duration of an API call, in seconds (`30` by default). See [Timeouts](../README.md#timeouts).
* **Immediate** Launch it immediately; otherwise, the first query will occur after the delay specified by `Sample=`.
* **Disabled** starts as disabled
* **DoNotSimulate** disable it if Marcel is running in "Simulate" mode.

### Subsection **State=

The **State=** subsection allows you to specify which state to look for and how to submit it.

* **state_Topic=** Topic to publish to
* **state_Retained** a retained message
* **state_QoS=** QoS of the message (`0`, `1` or `2`, `0` by default)
* **state_Disabled** this state is initially disabled
* **state_DoNotSimulate** this state is ignored when Marcel is running in "Simulate" mode
* **state_Func=** Acceptance function (**mod_Lua** needed).

Arguments :

	* Section id
 	* State id
  	* state's value

Return :

	* `true` : the value is published
 	* `false` or nothing : the value is not published
<!--  	* *string* send the command with *string* as argument  -->
# Usage

> [!TIP]
> The most efficient way to implement querying is as follows:
> - Create Probe sections with Sample=-1 to retrieve the initial value at startup.
> - In the TaHoma definition, use the Expect= parameter to process events corresponding to your target probes.
> 
> Naturally, the same Topic must be specified for both.

The example in the 'Config' folder demonstrates this perfectly:

- `50-*` probes broadcasts initial data at Marcel startup.
- Subsequent updates are pulled from TaHoma events, in `30_MyTaHoma`, and sent to the same topics.

Corresponding MQTT messages :
```
20260404 19:44:55	"maison/TestAirQualitySensor/CO2"	"727"
20260404 19:49:58	"maison/TestAirQualitySensor/CO2"	"734"
20260404 19:55:00	"maison/TestAirQualitySensor/CO2"	"768"
20260404 20:00:02	"maison/TestAirQualitySensor/CO2"	"729"
20260404 20:04:03	"maison/TestAirQualitySensor/Temperature"	"18"
20260404 20:06:04	"maison/TestAirQualitySensor/CO2"	"757"
20260404 20:11:06	"maison/TestAirQualitySensor/CO2"	"730"
20260404 20:16:08	"maison/TestAirQualitySensor/CO2"	"810"
20260404 20:21:11	"maison/TestAirQualitySensor/CO2"	"859"
20260404 20:26:13	"maison/TestAirQualitySensor/CO2"	"810"
20260404 20:30:15	"maison/TestAirQualitySensor/RelativeHumidity"	"58.9"
20260404 20:32:16	"maison/TestAirQualitySensor/CO2"	"864"
20260404 20:33:16	"maison/TestAirQualitySensor/Temperature"	"18.3"
20260404 20:37:19	"maison/TestAirQualitySensor/CO2"	"833"
20260404 20:42:20	"maison/TestAirQualitySensor/CO2"	"836"
20260404 20:47:23	"maison/TestAirQualitySensor/CO2"	"860"
```

Note that updates are only triggered by value changes. In my environment, `CO2` updates frequently, while `temperature` and `humidity` levels remain stable for longer periods.

# Build dependencies

This module requires `libcurl` and `libjson-c` libraries.

