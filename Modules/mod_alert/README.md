mod_alert
====

Handles **alerts** and **notifications**.

## Difference between Alerts and Notifications

A message is sent for every **notification** received, whereas Marcel keeps track of **alerts** state : 
a message is only sent when an alert is raised or cleared, but it sent only once when an alert is signaled many times without being cleared.

## Directives accepted by all kinds of sections handled by mod_alert

### Actions directives
* **RESTUrl=** call a REST web service
* **OSCmd=** issue an OS command

In each command line, the following replacement is done :
* `%t%` is replaced by the title
* `%m%` is replaced by the message

> [!IMPORTANT]
> For security reasons, `OSCmd=` is not executed if the title contains other characters than
> letters (accented ones too, in UTF-8), digits, `_`, `.`, `-` and single spaces (and no word may start with `-`).
>
> As the title may contain spaces (i.e. a section named `Marcel info`), `%t%` must be enclosed
> in single quotes in `OSCmd=`, otherwise the shell splits it in several arguments :  
> `OSCmd=mail -s 'Alert : %t%' me@example.com`

Example :
`RESTUrl=https://wirepusher.com/send?id=YoUrAPIKeY&title=Test:%t%&message=%m%&type=Test`

### Other

* **DontVerifySSL** : the REST server's SSL certificate is not verified (as for *mod_TaHoma*).<br>
By default, it is verified : use this option only for a server with a self-signed certificate,
as it allows a "man in the middle" to catch the URL, and so the API key it may contain.
* **Timeout=** : maximum duration of `OSCmd=` and `RESTUrl=`, in seconds (`30` by default).
A command still running after this delay is killed, with its children : it must not wait for something
(i.e. an interactive input). On timeout, the section is set in error until the next successful execution
(see [Timeouts](../README.md#timeouts)).
* **Disabled** : This section starts disabled (see *mod_OnOff*)
* **DoNotSimulate** disables this section when running in simulation mode.

## Alerts

A message is sent only when an alert is **set** or **cleared**.

A typical use case is regular monitoring (*let say regarding a fridge temperature, every 5 minutes*) reporting an error condition (*temperature too high*). 
- If communicating through notifications, a message will be sent at every sample, *so every 5 minutes*. 
- Using **alerts**, a message will be sent once the temperature goes outside range, the alerts' counter will be increased, and another one will be sent when the temperature is corrected : Alerts avoid being spammed by the same error condition.

### Accepted global directives

* **AlertsCounterTopic=** if set, send the number of alerts every time an alert is raised or cleared.

Example :
`AlertsCounterTopic=%ClientID%/AlertsCounter`

* **ConsidersInternalErrors** if set, the amount of Marcel's sections in error is taken in account for the counter 

### Additional topics

Following topics are used as well when alerting :

- When an alert is raised, a message to `%MarcelID%/Error` is published
- When cleared, `%MarcelID%/Log/Corrected` is published

### Alert sections

> [!NOTE]  
> there is no segregation between alerts created by **$alert** or ***RaiseAlert=** , they are handled the same way internally (in other words, an **$alert** can be cleared by ***CorrectAlert=**) .

#### $alert

**$alert** is supported mostly for compatibility purposes with some of my ancient tools. It is suggested to use ***RaiseAlert=** instead, which is more versatile and powerful. In the other hand, it can be used as the *default alerting channel*.

**$alert** messages are received from `Alert/#` topic, where the topic name's trailing part determines the *title*, the payload being the message. 

If the first character of the payload is a '**S**' or '**s**', the alert is raised; any other character means the alert is over.
- With a '**S**' both `RESTUrl=` and `OSCommand=` are triggered.
- With a '**s**' only `OSCommand=` is called.

Only one can exist and is impersonated by a "*$alert*" section (if needed to be disabled by the **OnOff** module). 

#### \*RaiseAlert= and \*CorrectAlert=

Several \*RaiseAlert= and \*CorrectAlert= sections could coexist : it's allowing different actions to trigger, but again, there is no segregation between Alerts, every \*CorrectAlert= can clear an alert raised by any \*RaiseAlert= or even $alert.

##### Directives accepted by both \*RaiseAlert= and \*CorrectAlert=

- **Topic=** directive indicates which is the topic to listen to.

##### Directives accepted only by \*RaiseAlert=

- **Quiet** directive indicates it's a **special** section without a topic, and
action commands are defined. This section is useful to raise an alert (i.e. while loading a backup at restart) without sending messages.

## Notifications

A message is sent for every **notification** received. So, if not correctly configured upstream, you may be spammed by zillions of messages. Consequently, **notifications** aim to report transitions' changes or punctual events.

### Notification sections

#### $unnamedNotification

**Unnamed Notification** is supported, mostly for compatibility purposes with some of my ancient tools. It is suggested to use **[Named Notification](###$namednotification=)** instead, which are more versatile and powerful. On the other hand, it can be used as a *default notification channel*.

**Unnamed Notification** messages are received from the `Notification/#` topic where the topic name's trailing part determines the *title*, the payload being the message. Only one can exist and is impersonated by a "*$unnamedNotification*" section (if needed to be disabled by **OnOff** module). 

If the payload starts with a '**S**', both `OSCmd=` and `RESTUrl=` are used ; Without 'S', only `OSCmd=` is triggered.

Example :
```
- topic : `Notification/My Example`
- payload : `SI want to tell you`
```

Will send "*I want to tell you*" on both `OSCmd=` and `RESTUrl=` channels with the title "*My Example*".

### $namedNotification=

**Named notifications** allow a more flexible in notification mechanism, as each and every notification can communicate with a different channel. As an example, I'm using [wirepusher](https://wirepusher.com/) to send notifications to my phone, and each named notification targets a different message "type" that can be segregated at wirepusher's side.

Unlike unnamed notifications, both `OSCmd=` and `RESTUrl=` are triggered if present, whatever the payload's content.

**Named notification** are received from the `nNotification/<names>/<title>` topic, where the argument is the list of notification to be considered.

Example : 
```
- topic `nNotification/abc/my title`
- payload : `Seems ok`
```

will send "*Seems ok*" to notifications **a**, **b** and **c** with "*my title*" as ... title.

> [!IMPORTANT]  
> `$namedNotification=` argument is the section name and can be only 1 character long.

**Disabled** and **DoNotSimulate** directives can be used with named notifications.

## Objects exposed to Lua
### Exposed functions

> [!WARNING] 
> As of of Marcel v8.1, this API break upward compatibility. Exposing methods to Marcel's own object is not compatible with recent Lua version.

#### Legacy reporting
- **mod_alert.RiseAlert( *AlertID*, *Message to send* )** - Raise an alert as it was received on the `Alert/#` topic. Only `OSCmd=` is triggered.
- **mod_alert.RiseAlertREST( *AlertID*, *Message to send* )** - Raise an alert as it was received on the `Alert/#` topic. Both `OSCmd=` and `RESTUrl=` are triggered.
- **mod_alert.ClearAlert( *AlertID*, *Message to send* )** - Clear an alert as it was received on the `Alert/#` topic. Both `OSCmd=` and `RESTUrl=` are triggered.

- **mod_alert.SendNotification( *AlertID*, *Message to send* )** - Send a notification as if it were received on the `Notification/#` topic. Only `OSCmd=` is triggered.
- **mod_alert.SendNotificationREST( *AlertID*, *Message to send* )** - Send a notification as if it were received on a `Notification/#` topic. Both `OSCmd=` and `RESTUrl=` are triggered.

#### Named reporting

- **mod_alert.RiseAlert( *AlertID*, *Message to send*, *name* )** - Raise an alert as it was received on the *name* `\*RaiseAlert=` topic.
- **mod_alert.ClearAlert( *AlertID*, *Message to send*, *name* )** - Clear an alert as it was received on the *name* `\*CorrectAlert=` topic.
- **mod_alert.SendNamedNotification( *Notifications names*, *AlertID*, *Message to send* )** - Send notifications as per the provided names
- **mod_alert.NamedNotifications()** - Return an iterator to Named Notifications (take a look at mod_lua for an example)
- **mod_alert.FindNamedNotifications( *name* )** - find a Named Notification by its name.

##### Named notifications' own methods
`mod_alert.NamedNotifications()` and `FindNamedNotifications()` return NamedNotification objects having the following methods :
- **getName()** - Returns the NamedNotification's name.
- **isEnabled()** - returns if the NamedNotification is enabled (disable flag)

#### Misc
- **mod_alert.SendAlertsCounter()** - Send an alert counter if `AlertsCounterTopic=` is defined
- **mod_alert.ListAlert()** - Generate a list of all alerts' names.

> [!NOTE]
> Notez-bien : ListAlert() is pushing a string per alert, which is not the best way to handle a large amount (but we are not expecting zillion alerts at a time, do we ?). The reason not to use an iterator is it would need to lock alerts list during iterating. It may lead to alert in race condition. 
> Have a look in `Config/scripts` directory for an example how to save/restore alerts list.

