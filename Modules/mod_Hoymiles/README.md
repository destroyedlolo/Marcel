mod_Hoymiles
====

Computes figures from **Hoymiles** micro-inverters' data, as published on MQTT.  

> [!NOTE]
> [json-c](https://github.com/json-c/json-c/wiki) is needed.


## Accepted global directives
none

## Section Hoymiles

Real time production.

### Directives

* **Topic=** Topic where the DTU publishes its JSON data (mandatory)
* **QoS=** QoS of the subscription (`0` by default)
* **PowerTopic=** Topic to publish the power to
* **PowerQoS=** its QoS (`0`, `1` or `2`, `0` by default)
* **EfficiencyTopic=** Topic to publish the efficiency to
* **EfficiencyQoS=** its QoS (`0`, `1` or `2`, `0` by default)
* **SelfSufficiencyTopic=** Topic to publish the self-sufficiency to
* **SelfSufficiencyQoS=** its QoS (`0`, `1` or `2`, `0` by default)
* **Retained** figures are published as retained messages
* **Func=** user validation function (see below; **mod_Lua** needed)
* **Disabled** start this section disabled

Each figure is optional (only published if its topic is set), but at least one has to be set.

### incoming topics

As example : `homeassistant/sensor/MI-4161A389C841/quick/state`

```
{
  "grid_on_p": 56.6,
  "pv1_p": 32.2,
  "pv2_p": 27.7,
  "sys_pv_p": 59.9,
  "sys_plug_p": 56.6,
  "sys_grid_p": 598.0,
  "sys_load_p": 654.6,
  "sys_sp_p": 0
}
```
With
| Field | Value | Meaning |
| :--- | :--- | :--- |
| **`grid_on_p`** | `56.6` W | **On-grid AC output power** delivered to your home circuit by this specific microinverter (after DC-to-AC conversion losses). |
| **`pv1_p`** | `32.2` W | **Solar panel 1 DC power** coming into MPPT input 1. |
| **`pv2_p`** | `27.7` W | **Solar panel 2 DC power** coming into MPPT input 2. |
| **`sys_pv_p`** | `59.9` W | **Total system solar DC power** across all panels (`pv1_p` + `pv2_p` = 32.2 + 27.7 = 59.9 W). |
| **`sys_plug_p`** | `56.6` W | **Total AC power injected via the plug** across all connected Hoymiles microinverters in the system. |
| **`sys_grid_p`** | `598.0` W | **Utility grid power** measured by your smart meter. A positive value means you are importing electricity from the grid; a negative value indicates excess solar power being exported to the grid.<br>*(if a smart meter is connected).*  |
| **`sys_load_p`** | `654.6` W | **Total home power consumption** at that moment.<br>*(accurate only if a smart meter is connected).* |
| **`sys_sp_p`** | `0.0` W | **Smart Plug power** consumed by any smart plugs paired with your Hoymiles ecosystem (none currently active). |

From which following figures can be computed :
| Figure | Formula | Example above |
|---|---|---|
| Efficiency | `grid_on_p / sys_pv_p` (%) | 94.5 |
| Power | `sys_plug_p` (W) | 56.6 |
| Self-sufficiency | `sys_pv_p / sys_load_p` (%, at most 100) | 9.2 |

Values are published with one decimal.

* **Efficiency** is not published when there is no production (`sys_pv_p` is 0, i.e. at night).
* **Self-sufficiency** is the part of the consumption covered by the solar production. It is 100 % when
the production exceeds the consumption.<br>
Not to be confused with *self-consumption*, the part of the production consumed locally.

> [!NOTE]
> Additional topics (like .../device/state) are published, but they either duplicate smart meter
> readings or provide internal metrics (like per-PV energy) that aren't relevant to an EMS. I've left them out for now.

## User function
### Arguments

* **sectionid** Section identifier
* **payload** Received payload (JSON)

### Returned value

* **1** *boolean* :
  * if **true** figures are computed and published
  * if **false** or nothing (`nil`) the message is ignored

If the function fails (Lua error), the error is logged and figures are published.

## Error condition

An error condition is associated with each section. It is raised if the payload is not a valid JSON object or if a field
needed by a configured figure is missing or not a number (other figures are still published). It is cleared as soon as a valid message arrives.

The error condition is exposed to Lua by the **Hoymiles:inError()** method.
