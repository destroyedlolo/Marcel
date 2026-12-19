/* mod_Lua - Exposed functions
 *
 * 24/09/2022 - LF - First version
 * 11/09/2023 - LF - Add Sections
 */

#include "mod_Lua.h"	/* module's own stuffs */
#include "../Marcel/Version.h"
#include "../Marcel/MQTT_tools.h"

#include "mlSection.h"

#include <unistd.h>
#include <stdlib.h>

static int lmPublish(lua_State *L){
	int retain = 0;
	if(lua_gettop(L) < 2 || lua_gettop(L) > 4){
		publishLog('E', "In your Lua code, Publish() requires at least 2 arguments : topic, value and optionally retain and QoS");
		return 0;
	}

	const char *topic = luaL_checkstring(L, 1),
				*val = luaL_checkstring(L, 2);
	retain =  lua_toboolean(L, 3);

	lua_Integer qos = luaL_optinteger(L, 4, 0);
	if(qos < 0 || qos > 2){
		publishLog('E', "In your Lua code, Publish()'s QoS must be 0, 1 or 2");
		return 0;
	}

	mqttpublishQoS( cfg.client, topic, strlen(val), (void *)val, retain, (int)qos );

	return 0;
}

static int lmShutdown(lua_State *L){
	(void)L;
	exit(EXIT_SUCCESS);
}

static int lmLog(lua_State *L){
	if(lua_gettop(L) != 2){
		publishLog('E', "In your Lua code, Log() requires 2 arguments : severity and message");
		return 0;
	}

	const char *sev = luaL_checkstring(L, 1);
	const char *msg = luaL_checkstring(L, 2);

	publishLog( *sev, "%s", msg );	/* msg is NOT a format : it may contain user's data */

	return 0;
}

static int lmHostname(lua_State *L){
	lua_pushstring(L, cfg.hostname);
	return 1;
}

static int lmClientID(lua_State *L){
	lua_pushstring(L, cfg.ClientID);

	return 1;
}

static int lmVersion(lua_State *L){
	lua_pushstring(L, MARCEL_VERSION);

	return 1;
}

static int lmCopyright(lua_State *L){
	lua_pushstring(L, MARCEL_COPYRIGHT);

	return 1;
}

	/* Sections' iterator
	 * The current position is stored in the closure's upvalue : so
	 * several iterations can run at the same time (nested loops, ...).
	 * Sections' list doesn't change after the configuration.
	 */
static int lm_sinter(lua_State *L){
	struct Section *s = (struct Section *)lua_touserdata(L, lua_upvalueindex(1));

	if(!s)	/* End of the list */
		return 0;

	lua_pushlightuserdata(L, s->next);	/* next position */
	lua_replace(L, lua_upvalueindex(1));

	mod_Lua->pushSectionObject(L, s);
	return 1;
}

static int lmSections(lua_State *L){
	lua_pushlightuserdata(L, sections);	/* Iterator's starting position (upvalue) */
	lua_pushcclosure(L, lm_sinter, 1);

	return 1;
}

static int lmFindSection(lua_State *L){
	const char *sname = luaL_checkstring(L, 1);

	struct Section *s = findSectionByName(sname);
	if(!s)
		return 0;

	mod_Lua->pushSectionObject(L, s);
	return 1;
}

const struct luaL_Reg MarcelLib [] = {
	{"MQTTPublish", lmPublish},
	{"Shutdown", lmShutdown},
	{"Log", lmLog},
	{"Hostname", lmHostname},
	{"ClientID", lmClientID},
	{"Version", lmVersion},
	{"Copyright", lmCopyright},

	{"Sections", lmSections},
	{"FindSection", lmFindSection},
	{NULL, NULL}
};


