/* mod_Lua
 *
 * Add Lua's plugins to Marcel
 *
 * This file is part of Marcel project and is following the same
 * license rules (see LICENSE file)
 *
 * 21/09/2022 - LF - First version
 */

#include "mod_Lua.h"	/* module's own stuffs */
#include "mlSection.h"

#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <libgen.h>
#include <assert.h>

static struct module_Lua mod_Lua_storage;	/* Module's own structure */

	/* Expose function to Lua */
static int exposeFunctions( const char *name, const struct luaL_Reg *funcs){
#if LUA_VERSION_NUM > 501
	lua_newtable(mod_Lua->L);
	luaL_setfuncs (mod_Lua->L, funcs, 0);
	lua_pushvalue(mod_Lua->L, -1);	// pluck these lines out if they offend you
	lua_setglobal(mod_Lua->L, name); // for they clobber the Holy _G
#else
	luaL_register(mod_Lua->L, name, funcs);
#endif

	return 1;
}

static int exposeObjMethods( lua_State *L, const char *name, const struct luaL_Reg *funcs){
	luaL_newmetatable(L, name);
	lua_pushstring(L, "__index");
	lua_pushvalue(L, -2);
	lua_settable(L, -3);	/* metatable.__index = metatable */

#if LUA_VERSION_NUM < 503
	/* Insert __name field if Lua < 5.3
	 * on 5.3+, it's provided out of the box
	 */
	lua_pushstring(L, name);
	lua_setfield(L, -2, "__name");
#endif

	if(funcs){	/* May be NULL if we're creating an empty metatable */
#if LUA_VERSION_NUM > 501
		luaL_setfuncs( L, funcs, 0);
#else
		luaL_register(L, NULL, funcs);
#endif
	}

	return 1;
}


#if LUA_VERSION_NUM <= 501
	/* from lua-compat library */
static void *testudata(lua_State *L, int i, const char *tname){
	void *p = lua_touserdata(L, i);
	luaL_checkstack(L, 2, "not enough stack slots");
	if (p == NULL || !lua_getmetatable(L, i))
		return NULL;
	else {
		int res = 0;
		luaL_getmetatable(L, tname);
		res = lua_rawequal(L, -1, -2);
		lua_pop(L, 2);
		if (!res)
			p = NULL;
	}
	return p;
}
#endif

	/**
	 * @brief find user defined function
	 * @param name function name
	 * @return function identifier
	 */
static int findUserFunc( const char *name ){
	pthread_mutex_lock( &mod_Lua->onefunc );
	lua_getglobal(mod_Lua->L, name);
	if( lua_type(mod_Lua->L, -1) != LUA_TFUNCTION ){
		if(lua_type(mod_Lua->L, -1) != LUA_TNIL )
			publishLog('E', "\"%s\" is not a function, a %s", name, lua_typename(mod_Lua->L, lua_type(mod_Lua->L, -1)) );
		lua_pop(mod_Lua->L, 1);
		pthread_mutex_unlock( &mod_Lua->onefunc );
		return LUA_REFNIL;
	}

	int ref = luaL_ref(mod_Lua->L,LUA_REGISTRYINDEX);	/* Get the reference to the function */

	pthread_mutex_unlock( &mod_Lua->onefunc );
	return ref;
}

static void lockState(const char *s){
	pthread_mutex_lock( &mod_Lua->onefunc );

	if(cfg.debug)
		publishLog('D', "lock(%s) : %d (%p)", s, lua_gettop(mod_Lua->L), mod_Lua->L);
}

static void unlockState(const char *s){
	if(cfg.debug)
		publishLog('D', "unlock(%s) : %d (%p)", s, lua_gettop(mod_Lua->L), mod_Lua->L);

	pthread_mutex_unlock( &mod_Lua->onefunc );
}

static void pushNumber(const double val){
	lua_pushnumber( mod_Lua->L, val );
}

static void pushString(const char *val){
	lua_pushstring( mod_Lua->L, val );
}

static void pushNil(){
	lua_pushnil( mod_Lua->L );
}

static void pushFunctionId(int id){
	lua_rawgeti( mod_Lua->L, LUA_REGISTRYINDEX, id );
}

static int ml_exec(int narg, int nret){
	return lua_pcall( mod_Lua->L, narg, nret, 0);
}

static void ml_pop(int idx){
	return lua_pop( mod_Lua->L, idx );
}

static const char *getStringFromStack(int idx){
	return lua_tostring( mod_Lua->L, idx );
}

static bool getBooleanFromStack(int idx){
	return lua_toboolean( mod_Lua->L, idx );
}

static enum RC_readconf ml_readconf(uint8_t mid, const char *l, struct Section **section ){
	(void)mid;	/* unused : imposed by readconf()'s API */
	const char *arg;

	if((arg = striKWcmp(l,"UserFuncScript="))){	/* script to load */
		if(*section){
			publishLog('F', "UserFuncScript can't be part of a section");
			exit(EXIT_FAILURE);
		}

		struct lscript *n = malloc(sizeof(struct lscript));
		CHECK_ALLOC( n );

		char rp[PATH_MAX];
		if( !realpath(arg, rp) ){
			publishLog('F', "realpath(%s) : %s", arg, strerror( errno ));
			exit(EXIT_FAILURE);
		}
		
		n->script = strdup(rp);
		CHECK_ALLOC( n->script );
		n->next = NULL;

			/* Links */
		if(mod_Lua->last)
			mod_Lua->last->next = n;
		else
			mod_Lua->scripts = n;
		mod_Lua->last = n;

		if(cfg.verbose)	/* Be verbose if requested */
			publishLog('C', "\tUser functions definition script : %s", n->script);

		return ACCEPTED;
	} else if(*section){
		if((arg = striKWcmp(l, "Func="))){
			acceptSectionDirective( *section, "Func=" );

			(*section)->funcname = strdup(arg);
			CHECK_ALLOC( (*section)->funcname );

			if(cfg.verbose)	/* Be verbose if requested */
				publishLog('C', "\t\tFunction : %s", (*section)->funcname);

			return ACCEPTED;
		} else if((arg = striKWcmp(l, "Arg="))){
			acceptSectionDirective( *section, "Arg=" );

			(*section)->arg = strdup(arg);
			CHECK_ALLOC( (*section)->arg );

			if(cfg.verbose)	/* Be verbose if requested */
				publishLog('C', "\t\tArgument : %s", (*section)->arg);

			return ACCEPTED;
		}
	}

	return REJECTED;
}

/* ***
 * Module's initialisation function
 * ***/

static void clean_lua(void){
	lua_close(mod_Lua->L);
}

static void ml_postconfInit( uint8_t mid ){
	(void)mid;	/* unused : imposed by postconfInit()'s API */
	if(mod_Lua->scripts){
		if(cfg.verbose){
			lua_pushinteger(mod_Lua->L, 1 );
			lua_setglobal(mod_Lua->L, "MARCEL_VERBOSE");
		}

#ifdef DEBUG
		if(cfg.debug){
			lua_pushinteger(mod_Lua->L, 1 );
			lua_setglobal(mod_Lua->L, "MARCEL_DEBUG");
		}
#endif
		for(struct lscript *script = mod_Lua->scripts; script; script = script->next){
				/* dirname() may modify its argument.
				 * So let's do our own copie.
				 */
			char rp[PATH_MAX];
			strcpy(rp, script->script);

			lua_pushstring(mod_Lua->L, basename(rp) );
			lua_setglobal(mod_Lua->L, "MARCEL_SCRIPT");

			lua_pushstring(mod_Lua->L, dirname(rp) );
			lua_setglobal(mod_Lua->L, "MARCEL_SCRIPT_DIR");

#ifdef DEBUG
			if(cfg.debug)
				publishLog('d', "Executing '%s'", script->script);
#endif

			int err = luaL_loadfile(mod_Lua->L, script->script) || lua_pcall(mod_Lua->L, 0, 0, 0);
			if(err){
				publishLog('F', "'%s' : %s", script->script, lua_tostring(mod_Lua->L, -1));
				exit(EXIT_FAILURE);
			}
		}
	}
}

void InitModule( void ){
	initModule((struct Module *)&mod_Lua_storage, "mod_Lua");

	mod_Lua_storage.module.readconf = ml_readconf;
	mod_Lua_storage.module.postconfInit = ml_postconfInit;

	mod_Lua_storage.scripts = NULL;
	mod_Lua_storage.last = NULL;
	mod_Lua_storage.exposeFunctions = exposeFunctions;
	mod_Lua_storage.findUserFunc = findUserFunc;
	mod_Lua_storage.lockState = lockState;
	mod_Lua_storage.unlockState = unlockState;
	mod_Lua_storage.pushNumber = pushNumber;
	mod_Lua_storage.pushString = pushString;
	mod_Lua_storage.pushNil = pushNil;
	mod_Lua_storage.pushFunctionId = pushFunctionId;
	mod_Lua_storage.exec = ml_exec;
	mod_Lua_storage.pop = ml_pop;
	mod_Lua_storage.getStringFromStack = getStringFromStack;
	mod_Lua_storage.getBooleanFromStack = getBooleanFromStack;
	mod_Lua_storage.exposeObjMethods = exposeObjMethods;
	mod_Lua_storage.initSectionSharedMethods = initSectionSharedMethods;
	mod_Lua_storage.pushSectionObject = pushSectionObject;

#	if LUA_VERSION_NUM <= 501
	mod_Lua_storage.testudata = testudata;
#	endif

	registerModule( (struct Module *)&mod_Lua_storage );	/* Register the module */

	mod_Lua_storage.L = luaL_newstate();		/* opens Lua */
	luaL_openlibs( mod_Lua_storage.L );	/* and it's libraries */

	atexit(clean_lua);

	mod_Lua = &mod_Lua_storage;

		/* Expose some functions in Lua */
	exposeFunctions("Marcel", MarcelLib);
}
