V9 is mostly a security and robustness release : configuration syntax is kept, but some
behaviours changed. Here are the points to check when upgrading from V8.

# Compilation

- Rerun `bash remake.sh` : some modules have new source files (i.e. `mod_RFXtrx`).
- Rebuild **all** modules : internal structures shared with Marcel's core changed.
A module built for V8 can't be used with V9.

# Global settings

- **User=** and **Password=** allow Marcel to authenticate against the broker.<br>
Securing the broker is strongly recommended : see [Recommended Mosquitto settings](Modules/Marcel/README.md#recommended-mosquitto-settings).
- `SIGTERM` is now handled as `SIGINT` : Marcel disconnects cleanly from the broker before exiting.
- `Include=` honours variables substitution (`%ClientID%`, `%Hostname%`) and leading spaces.
- **Marcel exits only on configuration errors.** Runtime failures (device or service unreachable, ...)
set the concerned section in error, other sections keep running.
- **Broker=** may be repeated : the following ones are fallback brokers, tried in order.
- New **StatusTopic=** directive : Marcel's status (`online` / `offline`) with a *Last Will*.
- New **Timeout=** directive : network requests, `OSCmd=` and transceivers' acknowledges are bounded
(30 s by default, 5 s for *mod_RFXtrx*'s commands). Previously, some of them could block forever.
On timeout, the section is set in error and an alert is raised. **An `OSCmd=` running longer than its
timeout is now killed.**
- New global **AlertQoS=** and **NotificationQoS=** directives : minimal QoS of alerts and notifications.
- New global **LogQoS=** directive : QoS of `Log/Fatal` and `Log/Error` (other logs stay in QoS 0).
- New **QoS=** directive for all sections having a topic (`state_QoS=` and `expect_QoS=` for TaHoma's
states and expectations). `0` by default, so nothing changes if it is not used.
- **Broker connection lost** : Marcel reconnects (every 10 seconds, forever) and subscribes again to its topics.
Previously, Marcel exited. Failing to connect at startup is still fatal.<br>
As the MQTT session is clean, retained messages are received again after a reconnection (as after a restart).

# Sections' name

Section's names are now checked : only letters (accented ones too, in UTF-8), digits, `_`, `.`, `-` and single spaces between words
are allowed (no leading, trailing or double space, no word starting by `-`).<br>
Marcel refuses to start if a name is invalid.

# Modules' specifics

## mod_alert

- `OSCmd=` is not executed anymore if the title (`%t%`) contains other characters than the ones allowed in sections' name.
- As titles may contain spaces, enclose `%t%` in single quotes : `OSCmd=mail -s 'Alert : %t%' me@example.com`
- REST servers' certificates (`RESTUrl=`) are now **verified**. For a self-signed certificate, add the new **DontVerifySSL** directive.

## mod_1wire

When a probe's file can't be opened, the error is now raised as an alert through **mod_alert** :
- topic `Alert/<section's name>` instead of `Alarm/<section's topic>`
- the alert is cleared as soon as the file can be opened again.

If some of your tools were listening to `Alarm/#`, they have to be updated.

## mod_RFXtrx

- Transceivers are now sections : `*RFXtrx=<name>` with `RFXtrx_Port=` inside.
`RTSCmd` sections refer to them with `RFXtrx=` (optional if only one transceiver is defined).
- The V8 global `RFXtrx_Port=` is still accepted (a warning is logged) : it defines a transceiver named `RFXtrx`.
- `ID=` is mandatory and checked.
- New `Func=` acceptance function.
- An unknown command doesn't set the section in error anymore.

## mod_TaHoma

- `Command` sections reject payloads containing `"`, `\` or control characters.
- A message handled by a `Command` section is not passed anymore to other sections listening to the same topic.
- If the TaHoma can't be reached, Marcel retries every minute. After **TaHoma_maxAttempts=** failed attempts
(10 by default, 0 : never give up), the section is set in error and events are not received anymore
(previously, events were silently not received anymore, without error).

## mod_Lua

`Marcel.Log()`'s message is not interpreted as a format anymore (`%` is displayed as is).
