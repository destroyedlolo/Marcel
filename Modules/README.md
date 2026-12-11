# modules documentation

**Marcel** is built on a modular architecture to facilitate the integration of new interfaces and features.  
Each of the modules is documented in its own directory.

## configuration

Lines starting with a hash (#) are ignored, as considered comments.<br>
Leading spaces and tabulations are ignored : indentation is only for readability.

### Sections' name

Section's names can only contain letters (accented ones too, in UTF-8), digits, `_`, `.`, `-` and single spaces between words
(no leading, trailing or double space, no word starting by `-`).<br>
As they are used in MQTT topics and in OS commands (i.e. `%t%` of *mod_alert*), any other character is refused.

### Variables substitution

Global substitution is applied across all configuration files:

* **%ClientID%** is replaced by the MQTT's ClientID. 
* **%Hostname%** is replaced by the hostname.

### Enabling modules

Copy and customize from the module's `Config` subdirectory to your main configuration directory. Then restart **Marcel**

### Debugging your configuration

The configuration can be tested using the `-t` flag : Marcel will ensure the syntax is correct and exits.

`-v` flag will make Marcel verbose : display how it understands the configuration, and display some runtime figures.

`-d` (if Marcel has been compiled for) will display debugging information, mostly technical runtime information.

## specific modules

Modules' specific information can be found in their own directories.

Among the modules, the following ones have some specificities.

### Marcel

This directory contains mandatory core features and modules. Consequently, it can't be disabled.

### mod_lua

This module provides **Lua** support for other modules. If enabled, it enables user functions and scripts.

> [!IMPORTANT]
> **mod_Lua** has to be loaded (`LoadModule=mod_Lua.so`) **before** the modules using it : that's why its
> configuration file is named `05_mod_Lua`. Otherwise, Lua methods of modules loaded before it are silently not available.

### mod_Dummy

This module is providing an example of "*how to create your own module*". Its source code is extensively commented.  
As it doesn't provide anything useful, it is not expected to be enabled in a production environment.

> [!CAUTION]
> If you're creating a module, it's wise to avoid inter-module dependencies, except **mod_core** components and **mod_lua**.

When a dependency between modules is strictly necessary, use the `findModuleByName()` function to retrieve the
module's index in `modules[]` and access its callbacks. Always verify the return value of `findModuleByName()` : if it returns `MODULE_NOT_FOUND`,
the module is not loaded and cannot be used.<br>
**mod_Lua** is the exception : use the global `mod_Lua` pointer (`NULL` if not loaded).
