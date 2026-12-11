# Contributing to Marcel

Marcel rules aim at keeping it **simple, robust and predictable** : please read them
before proposing a change.

Module's architecture, versioning and development guidelines are described in
[How to create a module](Modules/How%20to%20create%20a%20module.md).

## Philosophy

- **Keep it simple.** A simple solution is preferred ("*pas d'usine à gaz*").
- **Portable, POSIX first.** Marcel aims to run on any POSIX system. Platform specific features
(i.e. Linux's i2c, inotify, eventfd, ...) are used only when there is no portable way, and are kept
in the modules that need them (`remake.sh` only builds them where they are available).
- **Windows is not a target.** 
- **TLS is reserved for "Pro" version.** The broker is expected to run on a trusted network
(see [Recommended Mosquitto settings](Modules/Marcel/README.md#recommended-mosquitto-settings)).

## Error handling

**Marcel stops only on configuration errors.**

- `exit(EXIT_FAILURE)` is allowed only while reading the configuration, in `postconfInit()`
and when the first connection to the broker fails.
- At runtime (device or remote service unreachable, unexpected data, ...), set the section in error
with `SectionError()`. If the section can't continue, let its thread die (`pthread_exit()`) :
other sections must keep running.
- Retries must be bounded and, when it makes sense, configurable (see `TaHoma_maxAttempts=`).
- The broker's connection lost is handled by Marcel's core : don't handle it in a module.

## Coding rules

- **Line endings** : LF only, never CR/LF.
- **Indentation** : tabs.
- **Subscriptions** : use `mqttsubscribe()`, never `MQTTClient_subscribe()` (topics are subscribed again
after a broker reconnection).
- **`processMsg()`** of a section must only accept messages of its own `Topic=` : for a topic without
wildcard, Marcel doesn't even call it for other topics (see `prepareTopicsFilter()`).
- **Buffers** : no unbounded `sprintf()` of data coming from outside (network, devices, MQTT payloads,
Lua). Use `snprintf()` / `vsnprintf()` and handle truncation, or size the buffer from the data itself
(`malloc()`, or a VLA only if its size is bounded : a huge VLA overflows the stack).
- **`assert()`** is only for internal invariants. Never put a side effect inside (it disappears
when compiled with `NDEBUG`) and never use it to check external data : it would kill Marcel at runtime.
- **Names** : section names are checked by `isValidName()`. Any external string used in a shell
command, a JSON document or a topic has to be checked as well.
- **Acceptance functions** (Lua `Func=`) : `true` accepts, `false` or nothing rejects.
- **Locale** : don't rely on the locale (`isalnum()`, ...) : results must be the same everywhere.

## Before proposing a change

1. **No warning** with `-Wall -Wextra -Wformat=2 -Wshadow` (the flags set by `remake.sh`),
both **with and without Lua**.
2. **Compile and run on a real target.**
3. **Hardware related changes** (RFXtrx, TaHoma, 1-wire, i2c, ...) : test on your own installation,
during a maintenance window if needed. Most devices exist in a single exemplar, so simulate what
can be (fake server, pty, `-S` simulation mode with `DoNotSimulate`) and say clearly in the pull request
what has really been tested on hardware and what hasn't.
4. **Documentation** :
   - update the module's `README.md` and its configuration skeleton (`Config/`),
   - add any behaviour change to the current migration guide (`Migrate to V9.md`),
   - bump the version in `Modules/Marcel/Version.h` and add a line to its history
(see [Versioning](Modules/How%20to%20create%20a%20module.md#versioning)).

## Patches

- **One patch per topic**, 
If `Dev` moved, rebase : a patch must apply as is, without depending on other pending patches.
- No CR in patches (some files, like `diagrams/Style.d2`, keep their own line endings : don't change them).
- Describe **why**, not only what, and list what has been tested.
