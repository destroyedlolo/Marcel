mod_ups
====

Get UPS information from a NUT server

### Accepted global directives
none

## Section UPS

> [!IMPORTANT]  
> Section ID is the identifier of the UPS in NUT server.

### Accepted directives
* **Sample=** Number of seconds between samples, in seconds
* **Topic=** root of topics
* **Timeout=** Maximum duration of a query (connection, request and response), in seconds (`30` by default). See [Timeouts](../README.md#timeouts).
* **Keep** Do not die in case of error, sleep until next run [optional]
* **Disabled** Section is disabled at startup [optional]
* **DoNotSimulate** disables this section when running in simulation mode.


## Example

An example is provided in `Config` subdirectory of the current one

With configuration like
```
*UPS=onduleur
	Topic=onduleur.dev
	Var=ups.load
```

current UPS load with be published as `onduleur.dev/ups.load`

