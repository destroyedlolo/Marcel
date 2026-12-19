Marcel's core and utilities
======

This directory contains Marcel's core and shared mandatory utilities codes.

### Global directives

* **ClientID=** ClientID to connect to the broker. 
In case you have more than one Marcel connected to a single broker you MUST set a unique ID per Marcel instance.<br>
If not set, a random identifier based on the host name and the process ID is used.

* **Broker=** MQTT Broker's URL [Mandatory]<br>
Example : 
`Broker=tcp://localhost:1883`<br>
It may be repeated to provide fallback brokers : they are tried in order at each (re)connection
(see [High availability](#high-availability)).

* **AlertQoS=** Minimal QoS (`0`, `1` or `2`, `0` by default) of alerts : `Alert/...` published by Marcel
(timeouts, 1-wire, DPD), alerts' subscriptions of *mod_alert* and its alerts counter.
* **NotificationQoS=** Minimal QoS (`0`, `1` or `2`, `0` by default) of notifications : DPD's notifications,
notifications' subscriptions of *mod_alert* and named notifications' status.<br>
A section's own **QoS=** is used if it is higher.
* **LogQoS=** QoS (`0`, `1` or `2`, `0` by default) of `Log/Fatal` and `Log/Error` logs. Other logs stay in QoS 0
(see [Logging](../../README.md#logging)).

* **StatusTopic=** Topic where Marcel's status is published (retained, QoS 1) :
`online` after each (re)connection, `offline` before a clean shutdown.
`offline` is also left to the broker as *Last Will* : the broker publishes it itself
if Marcel vanishes without disconnecting (crash, network or host failure).<br>
Example : `StatusTopic=%ClientID%/Status`<br>
Not set by default (no Last Will).

* **User=** User name to authenticate against the broker.<br>
If not set, the connection is anonymous.

* **Password=** Password associated to **User=**.
> [!WARNING]
> Without TLS, it travels in clear text on the network : it protects
> against unwanted publishers, not against sniffing.<br>
> As it is stored in clear in the configuration, restrict access to the file :
> `chmod 600` and owned by the user running Marcel.

* **LoadModule=** Load a module.<br>
Example : loading Lua module.<br>
`LoadModule=mod_Lua.so`

* **Include=** Load configuration files from provided directory.<br>

* **SubLast** indicates that all sections doing MQTT subscription
are grouped at the end of the configuration.<br>
It's an optimization option : Marcel will scan subscriptions from
the end of the configuration and will stop as soon as it found a section doesn't need an MQTT subscription.

* **Simulation** Run in simulation mode

> [!IMPORTANT]
> Securing the broker is part of Marcel's security : see [Recommended Mosquitto settings](#recommended-mosquitto-settings).

### Directive understood by almost all configuration files

* **Needs=** Ignore this configuration file is a module is not loaded.<br>
Example : only consider this configuration if `mod_dummy` is loaded<br>
`Needs=mod_dummy`

## Recommended Mosquitto settings

Marcel trusts the messages it receives, and some of them trigger actions
(shutters, OS commands of alerts, enabling or disabling sections, ...).
The broker is consequently the first line of defence.

Example of `/etc/mosquitto/conf.d/marcel.conf` :
```
# Listen only on the needed interface
# (127.0.0.1 if Marcel and all clients run on the same host)
listener 1883 192.168.0.10

# No anonymous access : only users defined in password_file can connect
allow_anonymous false
password_file /etc/mosquitto/passwd

# Who can read or write which topics
acl_file /etc/mosquitto/acl

# Reject oversized messages
message_size_limit 65536
max_packet_size 70000
```

* **listener** : the optional second argument binds the broker to a specific address.
* **allow_anonymous false** and **password_file** : users are created with<br>
`mosquitto_passwd -c /etc/mosquitto/passwd marcel` (`-c` only for the first one).<br>
Marcel connects with **User=** and **Password=**.
* **acl_file** : once set, a topic not granted in this file is denied.
Restrict write access especially to topics that trigger actions :
	* `Alert/#`, `Notification/#`, `nNotification/#` : alerts and notifications (may run `OSCmd=`)
	* `<ClientID>/OnOff/#`, `<ClientID>/NamedNotifOnOff/#` : enable / disable sections and notifications
	* command topics of `RTSCmd`, TaHoma's `Command`, `OutFile`, ... sections

	Example :
	```
	# Marcel itself
	user marcel
	topic readwrite #

	# A dashboard allowed to drive the shutters and to read everything
	user dashboard
	topic write maison/Volet/#
	topic read #
	```
* **message_size_limit** : maximum payload size accepted by the broker (default : no limit).<br>
Marcel keeps each incoming message in memory while processing it, and MQTT allows
payloads up to 256 MB : without this limit, a single message could exhaust Marcel's memory.
* **max_packet_size** : maximum size of a whole packet ; a client sending a larger one is disconnected
(default : no limit before Mosquitto 2.1, 2000000 bytes since).

Adapt both sizes if some of your clients publish large payloads (i.e. big JSON documents).
Then reload Mosquitto (`systemctl reload mosquitto`).

> [!WARNING]
> Without TLS, passwords and messages travel in clear on the network.

## High availability

Mosquitto has no cluster mode. Two complementary approaches :

* **A virtual IP** shared by two brokers (i.e. with *keepalived* / VRRP) : all clients (Marcel, Majordome, dashboards, ...)
use the virtual IP, so they all switch together to the backup broker and there is no "split brain".
Retained messages and sessions are not replicated : they are restored by the next periodic publications.
Marcel reconnects by itself and subscribes again to its topics.
* **Several `Broker=`** : Marcel tries them in order. All the clients have to use the same broker :
**the brokers have to be bridged**, otherwise Marcel and the other clients may end up on different brokers
and not see each other's messages.

In both cases, set **StatusTopic=** so that other components (i.e. Majordome) know when a Marcel is gone.
Sections' status is published on `<ClientID>/Change/<section>`.

On Marcel's host, let the service manager restart it (`Restart=on-failure` with systemd) :
Marcel only stops on configuration errors.
