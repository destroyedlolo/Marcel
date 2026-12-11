/* mod_RFXtrx
 *
 * Handle RFXtrx devices (like the RFXCom)
 *
 * This file is part of Marcel project and is following the same
 * license rules (see LICENSE file)
 *
 * 09/12/2026 - LF - V9 : transceivers are sections (*RFXtrx=), D2, Func=
 * 		Communication is in RFXdevice.c, RTS commands in RTSCmd.c
 */

#include "mod_RFXtrx.h"
#ifdef LUA
#	include "../mod_Lua/mod_Lua.h"
#endif
#include "../Marcel/MQTT_tools.h"

#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include <errno.h>

struct module_RFXtrx mod_RFXtrx;

/**
 * @brief Find a transceiver by its name
 * @return the transceiver or NULL if not found (or not a transceiver)
 */
struct section_RFXtrx *findTransceiver(const char *name){
	struct Section *s = findSectionByName(name);

	if(s && !strcmp(s->kind, "RFXtrx"))
		return (struct section_RFXtrx *)s;
	return NULL;
}

	/* ***
	 * Lua's custom figures
	 * ***/

static int publishCustomFiguresRFXtrx(struct Section *asection){
	(void)asection;	/* unused without Lua */
#ifdef LUA
	if(mod_Lua){
		struct section_RFXtrx *s = (struct section_RFXtrx *)asection;

		lua_newtable(mod_Lua->L);

		lua_pushstring(mod_Lua->L, "Port");
		lua_pushstring(mod_Lua->L, s->port);
		lua_rawset(mod_Lua->L, -3);

		pthread_mutex_lock(&s->lock);
		bool ready = s->ready;
		pthread_mutex_unlock(&s->lock);

		lua_pushstring(mod_Lua->L, "Ready");
		lua_pushboolean(mod_Lua->L, ready);
		lua_rawset(mod_Lua->L, -3);

		lua_pushstring(mod_Lua->L, "Error state");
		lua_pushboolean(mod_Lua->L, s->section.inerror);
		lua_rawset(mod_Lua->L, -3);

		return 1;
	} else
#endif
	return 0;
}

static int publishCustomFiguresRTSCmd(struct Section *asection){
	(void)asection;	/* unused without Lua */
#ifdef LUA
	if(mod_Lua){
		struct section_RTSCmd *s = (struct section_RTSCmd *)asection;

		lua_newtable(mod_Lua->L);

		lua_pushstring(mod_Lua->L, "DeviceID");			/* Push the index */
		lua_pushnumber(mod_Lua->L, s->did);	/* the value */
		lua_rawset(mod_Lua->L, -3);	/* Add it in the table */

		char t[9];
		sprintf(t, "%08x", s->did);

		lua_pushstring(mod_Lua->L, "DeviceID Hexa");
		lua_pushstring(mod_Lua->L, t);
		lua_rawset(mod_Lua->L, -3);

		lua_pushstring(mod_Lua->L, "Topic");
		lua_pushstring(mod_Lua->L, s->section.topic);
		lua_rawset(mod_Lua->L, -3);

		lua_pushstring(mod_Lua->L, "RFXtrx");
		lua_pushstring(mod_Lua->L, s->trx ? s->trx->section.uid : s->trxname);
		lua_rawset(mod_Lua->L, -3);

		lua_pushstring(mod_Lua->L, "Error state");			/* Push the index */
		lua_pushboolean(mod_Lua->L, s->section.inerror);	/* the value */
		lua_rawset(mod_Lua->L, -3);	/* Add it in the table */

		return 1;
	} else
#endif
	return 0;
}

	/* ***
	 * D2 documentation
	 * ***/

static void gend2RFXtrx(struct Section *sec){
	struct section_RFXtrx *s = (struct section_RFXtrx *)sec;

	fprintf(cfg.fd2, "%s: {\n"
		"\tlabel: \"%s\"\n"
		"\tclass: RFXtrx\n", getFqID(sec), sec->uid
	);
	if(s->port)
		fprintf(cfg.fd2,
			"\tport: \"%s\"\n"
			"\tport.class: Comment\n", s->port);
	genGeneralD2(sec);
	fputs("}\n", cfg.fd2);
}

static void gend2RTSCmd(struct Section *sec){
	struct section_RTSCmd *s = (struct section_RTSCmd *)sec;

		/* gend2() is called before postconfInit() : resolve the transceiver here */
	struct section_RFXtrx *trx = s->trxname ? findTransceiver(s->trxname) :
		(mod_RFXtrx.nbr_trx == 1 ? mod_RFXtrx.last_trx : NULL);

	fprintf(cfg.fd2, "%s: {\n"
		"\tlabel: \"%s\"\n"
		"\tclass: Command\n", getFqID(sec), sec->uid
	);
	genGeneralD2(sec);
	fputs("}\n", cfg.fd2);

	if(trx)
		fprintf(cfg.fd2, "%s -> %s \n", getFqID(&trx->section), getFqID(sec));
	else if(s->trxname)
		fprintf(cfg.fd2, "\"%s\" -> %s \n", s->trxname, getFqID(sec));

	if(sec->topic)
		fprintf(cfg.fd2, "\"%s\" -> %s  { class: lsubscribe }\n", sec->topic, getFqID(sec));
}

	/* ***
	 * Configuration
	 * ***/

/**
 * @brief Create a new transceiver section
 */
static struct section_RFXtrx *newTransceiver(uint8_t mid, const char *name){
	if(findSectionByName(name)){
		publishLog('F', "Section '%s' is already defined", name);
		exit(EXIT_FAILURE);
	}

	struct section_RFXtrx *nsection = malloc(sizeof(struct section_RFXtrx));
	CHECK_ALLOC( nsection );
	char *uid = strdup(name);
	CHECK_ALLOC( uid );
	initSection( (struct Section *)nsection, mid, ST_RFXTRX, uid, "RFXtrx");

	nsection->port = NULL;
	nsection->ready = false;
	pthread_mutex_init( &nsection->lock, NULL );
	memset( &nsection->buff, 0, sizeof(nsection->buff) );

	nsection->section.postconfInit = RFXtrx_postconfInit;	/* Hardware initialisation */
	nsection->section.publishCustomFigures = publishCustomFiguresRFXtrx;
	nsection->section.gend2 = gend2RFXtrx;

	mod_RFXtrx.nbr_trx++;
	mod_RFXtrx.last_trx = nsection;

	if(cfg.verbose)
		publishLog('C', "\tEntering RFXtrx section '%s' (%04x)", nsection->section.uid, nsection->section.id);

	return nsection;
}

static enum RC_readconf readconf(uint8_t mid, const char *l, struct Section **section ){
	const char *arg; /* Argument of the configuration directive */

	if(!*section && (arg = striKWcmp(l,"RFXtrx_Port="))){
			/* Legacy (V8) global directive : creates an implicit
			 * transceiver named "RFXtrx"
			 */
		if(mod_RFXtrx.legacy){
			publishLog('F', "RFXtrx_Port= can be only defined once");
			exit(EXIT_FAILURE);
		}
		mod_RFXtrx.legacy = true;

		struct section_RFXtrx *trx = newTransceiver(mid, "RFXtrx");
		trx->port = strdup(arg);
		CHECK_ALLOC( trx->port );

		publishLog('W', "Global RFXtrx_Port= is deprecated : use a '*RFXtrx=' section");
		if(cfg.verbose)
			publishLog('C', "\t\tPort : '%s'", trx->port);

		return ACCEPTED;	/* We're not entering in this section */
	} else if((arg = striKWcmp(l,"*RFXtrx="))){	/* Transceiver */
		*section = (struct Section *)newTransceiver(mid, arg);
		return ACCEPTED;
	} else if((arg = striKWcmp(l,"*RTSCmd="))){	/* RTS command */
		if(findSectionByName(arg)){
			publishLog('F', "Section '%s' is already defined", arg);
			exit(EXIT_FAILURE);
		}

		struct section_RTSCmd *nsection = malloc(sizeof(struct section_RTSCmd));
		CHECK_ALLOC( nsection );
		char *uid = strdup(arg);
		CHECK_ALLOC( uid );
		initSection( (struct Section *)nsection, mid, ST_CMD, uid, "RTSCmd");

		nsection->section.publishCustomFigures = publishCustomFiguresRTSCmd;
		nsection->section.gend2 = gend2RTSCmd;

			/* This section is processing MQTT messages */
		nsection->section.postconfInit = RTSCmd_postconfInit;	/* Checks & subscribe */
		nsection->section.processMsg = RTSCmd_processMQTT;		/* Processing */

		nsection->trxname = NULL;
		nsection->trx = NULL;
		nsection->did = 0;
		nsection->didset = false;

		if(cfg.verbose)
			publishLog('C', "\tEntering RTSCmd section '%s' (%04x)", nsection->section.uid, nsection->section.id);

		*section = (struct Section *)nsection;	/* we're now in a section */
		return ACCEPTED;
	} else if(*section && ((*section)->id & 0xff) == mid){
			/* Directives of our own sections only : the same keyword may
			 * be used by another module.
			 */
		if((arg = striKWcmp(l,"RFXtrx_Port="))){
			acceptSectionDirective(*section, "RFXtrx_Port=");
			((struct section_RFXtrx *)*section)->port = strdup(arg);
			CHECK_ALLOC( ((struct section_RFXtrx *)*section)->port );

			if(cfg.verbose)
				publishLog('C', "\t\tPort : '%s'", ((struct section_RFXtrx *)*section)->port);

			return ACCEPTED;
		} else if((arg = striKWcmp(l,"RFXtrx="))){
			acceptSectionDirective(*section, "RFXtrx=");
			((struct section_RTSCmd *)*section)->trxname = strdup(arg);
			CHECK_ALLOC( ((struct section_RTSCmd *)*section)->trxname );

			if(cfg.verbose)
				publishLog('C', "\t\tRFXtrx : '%s'", ((struct section_RTSCmd *)*section)->trxname);

			return ACCEPTED;
		} else if((arg = striKWcmp(l,"ID="))){
			acceptSectionDirective(*section, "ID=");

			char *end;
			errno = 0;
			unsigned long v = strtoul(arg, &end, 0);
			if(errno || end == arg || *end || v > 0xffffffffUL){
				publishLog('F', "[%s] Invalid ID '%s'", (*section)->uid, arg);
				exit(EXIT_FAILURE);
			}

			((struct section_RTSCmd *)*section)->did = (uint32_t)v;
			((struct section_RTSCmd *)*section)->didset = true;

			if(cfg.verbose)
				publishLog('C', "\t\tID : %08x", ((struct section_RTSCmd *)*section)->did);

			return ACCEPTED;
		}
	}

	return REJECTED;
}

static bool mr_acceptSDirective( uint8_t sec_id, const char *directive ){
	if( !strcmp(directive, "Disabled") ||
		!strcmp(directive, "DoNotSimulate") ||
		!strcmp(directive, "desc=") ||
		!strcmp(directive, "ecom=") ||
		!strcmp(directive, "group=")
	)
		return true;	/* Shared by all our sections */

	if(sec_id == ST_CMD){
		if( !strcmp(directive, "ID=") )
			return true;
		else if( !strcmp(directive, "Topic=") )
			return true;
		else if( !strcmp(directive, "QoS=") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "Timeout=") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "RFXtrx=") )
			return true;
		else if( !strcmp(directive, "Func=") )
			return true;
	} else if(sec_id == ST_RFXTRX){
		if( !strcmp(directive, "RFXtrx_Port=") )
			return true;
	}
	return false;
}

	/* ***
	 * Lua's methods
	 * ***/

#ifdef LUA
static int so_inError(lua_State *L){
	struct section_RTSCmd **s = luaL_testudata(L, 1, "RTSCmd");
	luaL_argcheck(L, s != NULL, 1, "'RTSCmd' expected");

	lua_pushboolean(L, (*s)->section.inerror);
	return 1;
}

static const struct luaL_Reg soM[] = {
	{"inError", so_inError},
	{NULL, NULL}
};

static int st_inError(lua_State *L){
	struct section_RFXtrx **s = luaL_testudata(L, 1, "RFXtrx");
	luaL_argcheck(L, s != NULL, 1, "'RFXtrx' expected");

	lua_pushboolean(L, (*s)->section.inerror);
	return 1;
}

static const struct luaL_Reg stM[] = {
	{"inError", st_inError},
	{NULL, NULL}
};
#endif

void InitModule( void ){
	initModule((struct Module *)&mod_RFXtrx, "mod_RFXtrx"); /* Identify the module */

		/* Callbacks */
	mod_RFXtrx.module.readconf = readconf;
	mod_RFXtrx.module.acceptSDirective = mr_acceptSDirective;

		/* Register the module */
	registerModule( (struct Module *)&mod_RFXtrx );

		/*
		 * Do internal initialization
		 */
	mod_RFXtrx.nbr_trx = 0;
	mod_RFXtrx.last_trx = NULL;
	mod_RFXtrx.legacy = false;

#ifdef LUA
	if(mod_Lua){ /* Is mod_Lua loaded ? */

			/* Expose shared methods */
		mod_Lua->initSectionSharedMethods(mod_Lua->L, "RTSCmd");
		mod_Lua->initSectionSharedMethods(mod_Lua->L, "RFXtrx");

			/* Expose mod_RFXtrx's own function */
		mod_Lua->exposeObjMethods(mod_Lua->L, "RTSCmd", soM);
		mod_Lua->exposeObjMethods(mod_Lua->L, "RFXtrx", stM);
	}
#endif
}
