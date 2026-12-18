/* mod_hoymiles
 *
 * Compute figures from Hoymiles' inverters "quick" data, as published
 * on MQTT by the DTU (i.e. homeassistant/sensor/<serial>/quick/state) :
 * 	{"grid_on_p":56.6,"pv1_p":32.2,"pv2_p":27.7,"sys_pv_p":59.9,
 * 	 "sys_plug_p":56.6,"sys_grid_p":598.0,"sys_load_p":654.6,"sys_sp_p":0.0}
 *
 * Published figures (each one is optional) :
 * 	- efficiency : grid_on_p / sys_pv_p (%)
 * 	- power : sys_plug_p (W)
 * 	- self-sufficiency : sys_pv_p / sys_load_p (%, at most 100 ; 100 without consumption)
 *
 * This file is part of Marcel project and is following the same
 * license rules (see LICENSE file)
 *
 */

#include "mod_hoymiles.h"
#include "../Marcel/MQTT_tools.h"
#ifdef LUA
#	include "../mod_Lua/mod_Lua.h"
#endif

#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stddef.h>
#include <json-c/json.h>

static struct module_hoymiles mod_hoymiles;

enum {
	SHM_HOYMILES = 0
};

static int publishCustomFiguresHM(struct Section *asection){
	(void)asection;	/* unused without Lua */
#ifdef LUA
	if(mod_Lua){
		struct section_hoymiles *s = (struct section_hoymiles *)asection;

		lua_newtable(mod_Lua->L);

		lua_pushstring(mod_Lua->L, "Error state");			/* Push the index */
		lua_pushboolean(mod_Lua->L, s->section.inerror);	/* the value */
		lua_rawset(mod_Lua->L, -3);	/* Add it in the table */

		return 1;
	} else
#endif
	return 0;
}

static void shm_postconfInit(struct Section *asec){
	struct section_hoymiles *s = (struct section_hoymiles *)asec;	/* avoid lot of casting */

		/* Sanity checks : configuration errors */
	if(!s->section.topic){
		publishLog('F', "[%s] Topic= must be set", s->section.uid);
		exit(EXIT_FAILURE);
	}

	if(!s->efficiency.topic && !s->power.topic && !s->selfsufficiency.topic){
		publishLog('F', "[%s] Nothing to publish : set at least one of EfficiencyTopic=, PowerTopic= or SelfSufficiencyTopic=", s->section.uid);
		exit(EXIT_FAILURE);
	}

#ifdef LUA
	if(mod_Lua){
		if(s->section.funcname){	/* if an user function defined ? */
			if( (s->section.funcid = mod_Lua->findUserFunc(s->section.funcname)) == LUA_REFNIL ){
				publishLog('F', "[%s] configuration error : user function \"%s\" is not defined", s->section.uid, s->section.funcname);
				exit(EXIT_FAILURE);
			}
		}
	}
#endif

		/* Subscribing */
	if(mqttsubscribe(s->section.topic, s->section.qos) != MQTTCLIENT_SUCCESS)	/* Error logged, retried after a broker reconnection */
		SectionError((struct Section *)s, true);
}

	/* Read a numerical field of the JSON object
	 * <- false if it is missing or not a finite number
	 */
static bool getFigure(struct json_object *obj, const char *name, double *val){
	struct json_object *v;

	if(!json_object_object_get_ex(obj, name, &v))
		return false;
	if(!json_object_is_type(v, json_type_double) && !json_object_is_type(v, json_type_int))
		return false;

	*val = json_object_get_double(v);
	return isfinite(*val);
}

	/* Publish a computed figure, if its topic is set */
static void hmPublish(struct section_hoymiles *s, struct hm_output *o, double val){
	if(!o->topic)
		return;

	char buf[32];
	int n = snprintf(buf, sizeof(buf), "%.1f", val);
	if(n < 0 || n >= (int)sizeof(buf)){	/* Can't happen with finite values, but ... */
		publishLog('E', "[%s] %s : value out of range", s->section.uid, o->topic);
		return;
	}

	mqttpublishQoS(cfg.client, o->topic, n, buf, s->section.retained, o->qos);
	publishLog('T', "[%s] %s -> %s", s->section.uid, o->topic, buf);
}

	/* Report a missing or invalid field */
static bool missing(struct section_hoymiles *s, const char *field){
	publishLog('E', "[%s] '%s' is missing or invalid", s->section.uid, field);
	return true;
}

static bool shm_processHM(struct Section *asec, const char *topic, char *payload){
	struct section_hoymiles *s = (struct section_hoymiles *)asec;	/* avoid lot of casting */

	if(mqtttokcmp(s->section.topic, topic, NULL))
		return false;	/* Let's try with other sections */

	if(isDisabled((struct Section *)s)){
#ifdef DEBUG
		if(cfg.debug)
			publishLog('d', "[%s] is disabled", s->section.uid);
#endif
		return true;
	}

	bool ret = true;
#ifdef LUA
	if(mod_Lua){
		if(s->section.funcid != LUA_REFNIL){	/* if an user function defined ? */
			mod_Lua->lockState("Hoymiles");
			mod_Lua->pushFunctionId( s->section.funcid );
			mod_Lua->pushString( s->section.uid );
			mod_Lua->pushString( payload );
			if(mod_Lua->exec(2, 1)){
				publishLog('E', "[%s] Hoymiles : %s", s->section.uid, mod_Lua->getStringFromStack(-1));
				mod_Lua->pop(1);	/* pop error message from the stack */
			} else {
				ret = mod_Lua->getBooleanFromStack(-1);	/* Check the return code */
				mod_Lua->pop(1);
			}
			mod_Lua->unlockState("Hoymiles");
		}
	}
#endif

	if(!ret){
		publishLog('T', "[%s] Data rejected by the user function", s->section.uid);
		return true;
	}

	struct json_object *obj = json_tokener_parse(payload);
	if(!obj || !json_object_is_type(obj, json_type_object)){
		publishLog('E', "[%s] Not a valid JSON object", s->section.uid);
		if(obj)
			json_object_put(obj);
		SectionError((struct Section *)s, true);
		return true;
	}

	bool inerror = false;
	bool pvok = false;	/* sys_pv_p is valid */
	double grid_on = 0, pv = 0, plug = 0, load = 0;

	if(s->efficiency.topic || s->selfsufficiency.topic){
		if(!(pvok = getFigure(obj, "sys_pv_p", &pv)))
			inerror = missing(s, "sys_pv_p");
	}

	if(s->efficiency.topic){
		if(!getFigure(obj, "grid_on_p", &grid_on))
			inerror = missing(s, "grid_on_p");
		else if(pvok && pv > 0)	/* No production (i.e. at night) : no efficiency */
			hmPublish(s, &s->efficiency, grid_on / pv * 100.0);
	}

	if(s->power.topic){
		if(!getFigure(obj, "sys_plug_p", &plug))
			inerror = missing(s, "sys_plug_p");
		else
			hmPublish(s, &s->power, plug);
	}

	if(s->selfsufficiency.topic){
		if(!getFigure(obj, "sys_load_p", &load))
			inerror = missing(s, "sys_load_p");
		else if(pvok){
			double ss = (load > 0) ? pv / load * 100.0 : 100.0;	/* No consumption : fully self-sufficient */
			if(ss > 100.0)	/* Production exceeds consumption : fully self-sufficient */
				ss = 100.0;
			hmPublish(s, &s->selfsufficiency, ss);
		}
	}

	json_object_put(obj);
	SectionError((struct Section *)s, inerror);	/* cleared as soon as a valid message arrives */

	return true;	/* we processed the message */
}

	/* QoS of an output */
static void readQoS(struct Section *sec, const char *directive, const char *arg, int *qos){
	if(strlen(arg) != 1 || *arg < '0' || *arg > '2'){
		publishLog('F', "[%s] %s '%s' is not a valid QoS (0, 1 or 2)", sec->uid, directive, arg);
		exit(EXIT_FAILURE);
	}
	*qos = *arg - '0';

	if(cfg.verbose)	/* Be verbose if requested */
		publishLog('C', "\t\t%s %d", directive, *qos);
}

	/* Topic of an output */
static void readTopic(struct Section *sec, const char *directive, const char *arg, const char **topic){
	*topic = strdup(arg);
	CHECK_ALLOC( *topic );

	if(cfg.verbose)	/* Be verbose if requested */
		publishLog('C', "\t\t%s '%s'", directive, *topic);
	(void)sec;
}

static enum RC_readconf readconf(uint8_t mid, const char *l, struct Section **section ){
	const char *arg;

	if((arg = striKWcmp(l,"*Hoymiles="))){
		if(findSectionByName(arg)){
			publishLog('F', "Section '%s' is already defined", arg);
			exit(EXIT_FAILURE);
		}

		struct section_hoymiles *nsection = malloc(sizeof(struct section_hoymiles));
		CHECK_ALLOC( nsection );
		char *name = strdup(arg);
		CHECK_ALLOC( name );
		initSection( (struct Section *)nsection, mid, SHM_HOYMILES, name, "Hoymiles");

		nsection->section.publishCustomFigures = publishCustomFiguresHM;
		nsection->section.postconfInit = shm_postconfInit;
		nsection->section.processMsg = shm_processHM;

		nsection->efficiency.topic = nsection->power.topic = nsection->selfsufficiency.topic = NULL;
		nsection->efficiency.qos = nsection->power.qos = nsection->selfsufficiency.qos = 0;

		if(cfg.verbose)	/* Be verbose if requested */
			publishLog('C', "\tEntering Hoymiles section '%s' (%04x)", nsection->section.uid, nsection->section.id);

		*section = (struct Section *)nsection;	/* we're now in a section */
		return ACCEPTED;
	} else if(*section && ((*section)->id & 0xff) == mid){	/* Only our own sections */
		struct section_hoymiles *s = *(struct section_hoymiles **)section;

		static const struct {
			const char *topic, *qos;
			size_t offset;
		} outputs[] = {
			{ "EfficiencyTopic=", "EfficiencyQoS=", offsetof(struct section_hoymiles, efficiency) },
			{ "PowerTopic=", "PowerQoS=", offsetof(struct section_hoymiles, power) },
			{ "SelfSufficiencyTopic=", "SelfSufficiencyQoS=", offsetof(struct section_hoymiles, selfsufficiency) }
		};

		for(size_t i = 0; i < sizeof(outputs)/sizeof(*outputs); i++){
			struct hm_output *o = (struct hm_output *)((char *)s + outputs[i].offset);

			if((arg = striKWcmp(l, outputs[i].topic))){
				acceptSectionDirective(*section, outputs[i].topic);
				readTopic(*section, outputs[i].topic, arg, &o->topic);
				return ACCEPTED;
			} else if((arg = striKWcmp(l, outputs[i].qos))){
				acceptSectionDirective(*section, outputs[i].qos);
				readQoS(*section, outputs[i].qos, arg, &o->qos);
				return ACCEPTED;
			}
		}
	}

	return REJECTED;
}

static bool mhm_acceptSDirective( uint8_t sec_id, const char *directive ){
	if(sec_id == SHM_HOYMILES){
		static const char *accepted[] = {
			"Disabled", "Topic=", "QoS=", "Retained", "Func=",
			"EfficiencyTopic=", "EfficiencyQoS=",
			"PowerTopic=", "PowerQoS=",
			"SelfSufficiencyTopic=", "SelfSufficiencyQoS=",
			NULL
		};

		for(const char **a = accepted; *a; a++)
			if(!strcmp(directive, *a))
				return true;	/* Accepted */
	}

	return false;
}

#ifdef LUA
static int shm_inError(lua_State *L){
	struct section_hoymiles **s = luaL_testudata(L, 1, "Hoymiles");
	luaL_argcheck(L, s != NULL, 1, "'Hoymiles' expected");

	lua_pushboolean(L, (*s)->section.inerror);
	return 1;
}

static const struct luaL_Reg shmM[] = {
	{"inError", shm_inError},
	{NULL, NULL}
};
#endif

void InitModule( void ){
	initModule((struct Module *)&mod_hoymiles, "mod_hoymiles");

	mod_hoymiles.module.readconf = readconf;
	mod_hoymiles.module.acceptSDirective = mhm_acceptSDirective;

	registerModule( (struct Module *)&mod_hoymiles );

#ifdef LUA
	if(mod_Lua){ /* Is mod_Lua loaded ? */

			/* Expose shared methods */
		mod_Lua->initSectionSharedMethods(mod_Lua->L, "Hoymiles");

			/* Expose module's own function */
		mod_Lua->exposeObjMethods(mod_Lua->L, "Hoymiles", shmM);
	}
#endif
}
