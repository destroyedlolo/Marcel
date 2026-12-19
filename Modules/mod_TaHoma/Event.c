/* Handle event from a TaHoma
 *
 * This file is part of Marcel project and is following the same
 * license rules (see LICENSE file)
 *
 * 23/03/2026 - LF - Creation
 */

/*** Event example
[
        deviceStates :
                [
                        value :
                                573
                        type :
                                1
                        name :
                                "core:CO2ConcentrationState"
                ]
        deviceURL :
                "zigbee://2095-0445-1705/58849/1#3"
        name :
                "DeviceStateChangedEvent"
]
***/

#include "mod_TaHoma.h"
#include "../Marcel/MQTT_tools.h"
#include "../Marcel/CURL_helpers.h"
#ifdef LUA
#	include "../mod_Lua/mod_Lua.h"
#endif

#include <stdlib.h>
#include <string.h>
#include <unistd.h>

	/* Connection's lost handling */
#define TAHOMA_RETRY_DELAY 60	/* Delay between connection attempts (seconds) */

	/* Register an events listener
	 * <- listener's id (malloc()ed) or NULL if failed
	 */
static char *registerListener(struct section_TaHoma *s){
	struct MemoryStruct buff = EMPTY_MEMCHUNK;
	char *id = NULL;

	bool ok = callAPIGW(s, "events/register", "", &buff);
	if(cfg.debug)
		publishLog('d', "[%s] response \"%s\"", s->section.uid, buff.memory ? buff.memory : "NULL");

	if(ok && buff.memory){
		struct json_object *reg_json = json_tokener_parse(buff.memory);
		const char *idobj = getObjString(reg_json, OBJPATH( "id", NULL ));
		if(idobj)
			id = strdup(idobj);
		else
			publishLog('E', "[%s] Can't find listener's id", s->section.uid);
		json_object_put(reg_json);
	}

	if(buff.memory)
		freeResponse(&buff);

	return id;
}

	/* (Re)connect to the TaHoma : register a listener,
	 * retrying every TAHOMA_RETRY_DELAY seconds.
	 * After TaHoma_maxAttempts= failed attempts (0 : never give up), the section stays in error
	 * and the thread dies (other sections keep running).
	 * <- listener's id (malloc()ed)
	 */
static char *connectTaHoma(struct section_TaHoma *s){
	for(unsigned int attempt = 1;; ++attempt){
		char *id = registerListener(s);
		if(id){
			if(attempt > 1)
				publishLog('W', "[%s] TaHoma reachable again after %u attempts", s->section.uid, attempt);
			SectionError(&s->section, false);
			return id;
		}

		SectionError(&s->section, true);

		if(s->maxattempts && attempt >= s->maxattempts){
			publishLog('E', "[%s] TaHoma still unreachable after %u attempts : giving up. Events are not received anymore", s->section.uid, attempt);
			pthread_exit(0);	/* The section stays in error */
		}

		if(s->maxattempts)
			publishLog('E', "[%s] TaHoma unreachable (attempt %u/%u) : retrying in %ds", s->section.uid, attempt, s->maxattempts, TAHOMA_RETRY_DELAY);
		else
			publishLog('E', "[%s] TaHoma unreachable (attempt %u) : retrying in %ds", s->section.uid, attempt, TAHOMA_RETRY_DELAY);
		sleep(TAHOMA_RETRY_DELAY);
	}
}

void *processEvent(void *actx){
	struct section_TaHoma *s = (struct section_TaHoma *)actx;

		/* Sanity checks */
	if(s->section.inerror){
		publishLog('F', "[%s] Unconfigured box. Dying ...", s->section.uid);
		SectionError((struct Section *)s, true);
		pthread_exit(0);
	}

		/* Registering the events handler */
	struct MemoryStruct buff = EMPTY_MEMCHUNK;
	char *idobj = connectTaHoma(s);

	if(cfg.debug)
		publishLog('d', "[%s] Listener ID : \"%s\"", s->section.uid, idobj);

	for(;;){
		char fetchreq[strlen("events//fetch") + strlen(idobj) +1];
		sprintf(fetchreq, "events/%s/fetch", idobj);	/* idobj changes after a reconnection */

		bool ok = callAPIGW(s, fetchreq, "", &buff);
		if(cfg.debug)
			publishLog('d', "[%s] Event resp: \"%s\"", s->section.uid, buff.memory ? buff.memory : "NULL data");

		if(!ok){	/* curl failure or HTTP error : the TaHoma is disconnected or our listener is lost */
			if(buff.memory)
				freeResponse(&buff);
			free(idobj);

			publishLog('E', "[%s] Lost connection with the TaHoma : reconnecting", s->section.uid);
			idobj = connectTaHoma(s);	/* The thread dies if the reconnection fails */
			continue;
		}

		if(buff.memory){
			struct json_object *parsed_json = json_tokener_parse(buff.memory);
			if(json_object_is_type(parsed_json, json_type_array)){
				size_t nbre = json_object_array_length(parsed_json);
				for(size_t i=0; i<nbre; ++i){
					struct json_object *entry = json_object_array_get_idx(parsed_json, i);
					const char *dev = getObjString(entry, OBJPATH( "deviceURL", NULL ));
					const char *ev = getObjString(entry, OBJPATH( "name", NULL ));
					if(!dev || !ev)	/* Not an event we can handle (avoid strcmp() on NULL) */
						continue;
					struct json_object *vals = getObj(entry,  OBJPATH( "deviceStates", NULL ) );
					if(json_object_is_type(vals, json_type_array)){
						size_t nbrev = json_object_array_length(vals);
						for(size_t j=0; j<nbrev; ++j){
							struct json_object *v = json_object_array_get_idx(vals, j);
							const char *name = getObjString(v, OBJPATH( "name", NULL ));
							if(!name)	/* Malformed state */
								continue;
							int type = getObjInt(v, OBJPATH( "type", NULL ));
							const char *lt = json_object_to_json_string(getObj(v,  OBJPATH( "value", NULL )));

							char l[strlen(lt)+1];
							if(type==3){	/* Remove "" */
								strcpy(l, lt + 1);
								char *p = strchr(l, '"');
								if(p)
									*p=0;
							} else
								strcpy(l, lt);

							if(cfg.debug)
								publishLog('d', "[%s] Event e:%s u:%s n:%s t:%d v:%s", s->section.uid, ev, dev, name, type, l);

								/* Look for matching entry */
							for(struct Expectation_definition *e = s->expectations; e; e = e->next){
								if(
									!strcmp(ev, e->event) &&
									!strcmp(dev, e->url) &&
									!strcmp(name, e->state)
								){
									if(e->value && strcmp(l, e->value)){
										publishLog('d', "[%s] value doesn't match \"%s\" vs \"%s\"", e->uid, l, e->value);
										continue;
									}

									if(cfg.debug)
										publishLog('d', "[%s] pub : %s", s->section.uid, e->topic);

									if(! (e->disabled || (e->dontSimulate && cfg.simulate)) ){
										const char *p;
										if(e->payload)
											p = e->payload;
										else
											p = l;

										bool ret = true;
#ifdef LUA
										if(mod_Lua){
											if(e->funcid != LUA_REFNIL){	/* if an user function defined ? */
												mod_Lua->lockState("TAcEvent");
												mod_Lua->pushFunctionId( e->funcid );
												mod_Lua->pushString( s->section.uid );
												mod_Lua->pushString( e->uid );
												mod_Lua->pushString( p );
												if(mod_Lua->exec(3, 1)){
													publishLog('E', "[%s] TaHoma expect \"%s\" : %s", s->section.uid, e->uid, mod_Lua->getStringFromStack(-1));
												mod_Lua->pop(1);	/* pop error message from the stack */
												} else {
						/* TODO
						 * If a string is returned, it replace the payload
						 * If nil is returned payload is NULL
						 */
													ret = mod_Lua->getBooleanFromStack(-1);	/* Check the return code */
													mod_Lua->pop(1);
												}
												mod_Lua->unlockState("TAcEvent");
											}
										}
#endif

										if(ret){
											mqttpublishQoS(cfg.client, e->topic, strlen(p), (void *)p, e->retained, e->qos );
											if(cfg.verbose)
												publishLog('I', "[%s][%s] value \"%s\"", s->section.uid, e->uid, p);
										} else 
											publishLog('T', "[%s][%s] Expect cancelled due to Lua function", s->section.uid, e->uid);
									} else if(cfg.debug)
										publishLog('d', "[%s][%s] is disabled", s->section.uid, e->uid);
									break;
								}
							}
						}
					}
				}
			} else if(cfg.debug)
				publishLog('E', "[%s] Not a JSON array", s->section.uid);

			json_object_put(parsed_json);
			freeResponse(&buff);
		}

		waitNextTick(&s->section.nextTick, s->section.sample);
	
	}

	char unregreq[strlen("events//unregister") + strlen(idobj) +1];
	sprintf(unregreq, "events/%s/unregister", idobj);
	if(cfg.debug)
		publishLog('d', "[%s] unregistering URI \"%s\"", s->section.uid, unregreq);
	
	callAPIGW(s, unregreq, "", &buff);

	if(cfg.debug)
		publishLog('d', "[%s] response \"%s\"", s->section.uid, buff.memory ? buff.memory : "NULL");

	if(buff.memory)
		freeResponse(&buff);
	free(idobj);

	pthread_exit(0);
}
