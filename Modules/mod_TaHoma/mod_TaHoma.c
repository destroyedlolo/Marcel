/* mod_TaHoma
 *
 * Steer Overkiz' TaHoma using local API
 *
 * This file is part of Marcel project and is following the same
 * license rules (see LICENSE file)
 *
 * 24/02/2025 - LF - Creation
 * 25/03/2026 - LF - Redesign to optimize
 */

#include "mod_TaHoma.h"
#include "../Marcel/MQTT_tools.h"
#ifdef LUA
#	include "../mod_Lua/mod_Lua.h"
#else
#	define LUA_REFNIL	(-1)	/* as in Section.c : keeps the code buildable without Lua */
#endif

#include <curl/curl.h>
#include <stdlib.h>
#include <errno.h>
#include <ctype.h>
#include <assert.h>

struct module_TaHoma mod_TaHoma;

static void gend2(struct Section *sec){
	struct section_TaHoma *s = (struct section_TaHoma *)sec;

	fprintf(cfg.fd2, "\"%s\": {\n"
		"\tlabel: \"%s\"\n"
		"\tclass: TaHoma\n", getFqID(sec), sec->uid
	);
	genGeneralD2(sec);
	fputs("}\n", cfg.fd2);

	for(struct Expectation_definition *e = s->expectations; e; e = e->next){
		fprintf(cfg.fd2, "\"%p_%s\" : {\n"
			"\tclass : Expectation\n"
			"\tlabel : \"%s\"\n"
			"\tstate : \"State: %s",
		sec, e->uid, e->uid, e->state);

		if(e->value)
			fprintf(cfg.fd2,"\\nValue: %s", e->value);
		
		fputs( "\"\n"
			"\tstate.class: Comment\n"
			"}\n",
		cfg.fd2);

		fprintf(cfg.fd2, "\"%s\" { class: Topic }\n", e->topic);
		fprintf(cfg.fd2, "%s -> \"%p_%s\" \n", getFqID(sec), sec, e->uid);
		fprintf(cfg.fd2, "\"%p_%s\" -> \"%s\" { class: lpublish }\n", sec, e->uid, e->topic);
	}
	fputs("\n", cfg.fd2);
}

static void gend2Probe(struct Section *sec){
	struct section_Probe *s = (struct section_Probe *)sec;

	struct section_TaHoma *tahoma = (struct section_TaHoma *)findSectionByName(s->device.TaHoma);
	if(tahoma && strcmp(tahoma->section.kind, "TaHoma"))
		tahoma = NULL;

	fprintf(cfg.fd2, "%s: {\n"
		"\tlabel: \"%s\"\n"
		"\tclass: Probe\n", getFqID(sec), sec->uid
	);
	genGeneralD2(sec);
	fputs("}\n", cfg.fd2);

	fprintf(cfg.fd2, "%s -> %s \n", tahoma ? getFqID(&tahoma->section) : s->device.TaHoma, getFqID(sec));

	for(struct State_definition *st = s->States; st; st = st->next){
		fprintf(cfg.fd2, "\"%s\".\"%s\" { class : State }\n", getFqID(sec), st->state);
		fprintf(cfg.fd2, "\"%s\" { class: Topic }\n", st->topic);
//		fprintf(cfg.fd2, "%s -> \"%s\" \n", getFqID(sec), st->state);
		fprintf(cfg.fd2, "\"%s\".\"%s\" -> \"%s\" { class: lpublish }\n", getFqID(sec), st->state, st->topic);
	}
}

static void gend2Command(struct Section *sec){
	struct section_AcCommand *s = (struct section_AcCommand *)sec;

	struct section_TaHoma *tahoma = (struct section_TaHoma *)findSectionByName(s->device.TaHoma);
	if(tahoma && strcmp(tahoma->section.kind, "TaHoma"))
		tahoma = NULL;

	fprintf(cfg.fd2, "%s: {\n"
		"\tlabel: \"%s\"\n"
		"\tclass: Command\n", getFqID(sec), sec->uid
	);
	genGeneralD2(sec);
	fputs("}\n", cfg.fd2);

	fprintf(cfg.fd2, "%s -> %s \n", tahoma ? getFqID(&tahoma->section) : s->device.TaHoma, getFqID(sec));
	fprintf(cfg.fd2, "\"%s\" -> %s  { class: lsubscribe }\n", sec->topic, getFqID(sec));
}

static void initTaHoma(struct Section *asec){
	struct section_TaHoma *s = (struct section_TaHoma *)asec;

	s->section.inerror = true;	/* By default, we're in error */

		/* Sanity check */
	if(!s->hostname || !s->ip || !s->token){
		publishLog('E', "[%s] TaHoma misses some parameters", s->section.uid);
		return;
	}

	for(struct Expectation_definition *i = s->expectations; i; i = i->next){
		if(!i->event || !i->url || !i->state || !i->topic){
			publishLog('E', "[%s] Expectation \"%s\" is missing some parameters",
				s->section.uid, i->uid
			);
			return;
		}
#ifdef LUA
		if(mod_Lua){
			if(i->funcname){	/* User function defined */
				if( (i->funcid = mod_Lua->findUserFunc(i->funcname)) == LUA_REFNIL ){
					publishLog('E', "[%s/%s] configuration error : user function \"%s\" is not defined.", s->section.uid, i->uid, i->funcname);
					SectionError((struct Section *)s, true);
				}
			}
		}
#endif
	}

		/* Build the url */
	s->url_len = strlen("https://:/enduser-mobile-web/1/enduserAPI/");
	s->url_len += strlen(s->ip);
	s->url_len += 5; /* port: 65535 */

	if(!(s->baseurl = malloc(s->url_len + 1))){
		publishLog('E', "[%s] Out of memory", s->section.uid);
		return;
	}
	sprintf(s->baseurl, "https://%s:%u/enduser-mobile-web/1/enduserAPI/", s->ip, s->port);
	s->url_len = strlen(s->baseurl);	/* Because the port length is unknown */

	if(cfg.debug)
		publishLog('d', "[%s] URL set to \"%s\"", s->section.uid, s->baseurl);

	s->section.inerror = false;	/* Initialisation completed */
}

static void initProbe(struct Section *asec){
	struct section_Probe *s = (struct section_Probe *)asec;

	s->device.section.inerror = false;

		/* Sanity check */
	if(!s->device.TaHoma){
		publishLog('E', "[%s] No TaHoma defined", s->device.section.uid);
		SectionError((struct Section *)s, true);
		return;
	}
	s->device.gateway = (struct section_TaHoma *)findSectionByName(s->device.TaHoma);
	if(!s->device.gateway || strcmp(s->device.gateway->section.kind, "TaHoma")){
		publishLog('E', "[%s] TaHoma \"%s\" not found", s->device.section.uid, s->device.TaHoma);
		SectionError((struct Section *)s, true);
		return;
	}
	if(s->device.gateway->section.inerror){
		publishLog('E', "[%s] TaHoma \"%s\" is not configured", s->device.section.uid, s->device.TaHoma);
		SectionError((struct Section *)s, true);
		return;
	}

	if(!s->device.url){
		publishLog('E', "[%s] No URL defined", s->device.section.uid);
		SectionError((struct Section *)s, true);
		return;
	}

	if(!s->States){
		publishLog('E', "[%s] No state defined", s->device.section.uid);
		SectionError((struct Section *)s, true);
		return;
	}

	for(struct State_definition *st = s->States; st; st = st->next){ /* states' sanity */
		if(!st->topic){
			publishLog('F', "[%s] State \"%s\" has no topic defined", s->device.section.uid, st->state);
			SectionError((struct Section *)s, true);
			return;
		}
#ifdef LUA
		if(mod_Lua){
			if(st->funcname){	/* User function defined */
				if( (st->funcid = mod_Lua->findUserFunc(st->funcname)) == LUA_REFNIL ){
					publishLog('E', "[%s/%s] configuration error : user function \"%s\" is not defined.", s->device.section.uid, st->state, st->funcname);
					SectionError((struct Section *)s, true);
				}
			}
		}
#endif
	}

		/* Building URL */
	CURL *curl = curl_easy_init();
	if(!curl){
		publishLog('E', "[%s] Curl init failed", s->device.section.uid);
		SectionError((struct Section *)s, true);
		return;
	}
	
	char *enc = curl_easy_escape(curl, s->device.url, 0);
	if(!enc){
		publishLog('E', "[%s] curl_easy_escape failed", s->device.section.uid);
		curl_easy_cleanup(curl);
		SectionError((struct Section *)s, true);
		return;
	}

	s->device.target_url = malloc(
		( 
			s->device.gateway->url_len +
			strlen("setup/devices//states") +
			strlen(enc)
		) +1);

	if(!s->device.target_url){
		publishLog('E', "[%s] No memory", s->device.section.uid);
		curl_free(enc);
		curl_easy_cleanup(curl);
		SectionError((struct Section *)s, true);
		return;
	}
	sprintf((char *)s->device.target_url, "%ssetup/devices/%s/states", s->device.gateway->baseurl, enc);

	curl_free(enc);
	curl_easy_cleanup(curl);

	if(cfg.debug)
		publishLog('d', "[%s] url : \"%s\"", s->device.section.uid, s->device.target_url);
		
	s->device.section.inerror = false;	/* Initialisation completed */
}

/*
 * Notez-bien : this function runs in Marcel's main thread.
 * In case of error, it MUST NOT call pthread_exit() (which would stop
 * the main thread, so no other section's thread would be launched) :
 * the section is set in error and target_url stays NULL, so the command
 * is ignored by so_processAcCommand().
 */
static void initCommand(struct Section *asec){
	struct section_AcCommand *s = (struct section_AcCommand *)asec;

	s->device.section.inerror = false;

		/* Sanity check */
	if(!s->device.TaHoma){
		publishLog('E', "[%s] No TaHoma defined", s->device.section.uid);
		SectionError((struct Section *)s, true);
		return;
	}
	s->device.gateway = (struct section_TaHoma *)findSectionByName(s->device.TaHoma);
	if(!s->device.gateway || strcmp(s->device.gateway->section.kind, "TaHoma")){
		publishLog('E', "[%s] TaHoma \"%s\" not found", s->device.section.uid, s->device.TaHoma);
		SectionError((struct Section *)s, true);
		return;
	}
	if(s->device.gateway->section.inerror){
		publishLog('E', "[%s] TaHoma \"%s\" is not configured", s->device.section.uid, s->device.TaHoma);
		SectionError((struct Section *)s, true);
		return;
	}

	if(!s->device.url){
		publishLog('E', "[%s] No URL defined", s->device.section.uid);
		SectionError((struct Section *)s, true);
		return;
	}

	if(!s->command){
		publishLog('E', "[%s] No Command defined", s->device.section.uid);
		SectionError((struct Section *)s, true);
		return;
	}

	if(!s->device.section.topic){
		publishLog('E', "[%s] No topic defined", s->device.section.uid);
		SectionError((struct Section *)s, true);
		return;
	}

#ifdef LUA
	if(mod_Lua){
		if(s->device.section.funcname){	/* if an user function defined ? */
			if( (s->device.section.funcid = mod_Lua->findUserFunc(s->device.section.funcname)) == LUA_REFNIL ){
				publishLog('E', "[%s] configuration error : user function \"%s\" is not defined. This command is disabled.", s->device.section.uid, s->device.section.funcname);
				SectionError((struct Section *)s, true);
				return;
			}
		}
	}
#endif

	s->device.target_url = malloc(
		( 
			s->device.gateway->url_len +
			strlen("exec/apply")
		) +1);

	if(!s->device.target_url){
		publishLog('E', "[%s] No memory", s->device.section.uid);
		SectionError((struct Section *)s, true);
		return;
	}

	sprintf((char *)s->device.target_url, "%sexec/apply", s->device.gateway->baseurl);

	if(cfg.debug)
		publishLog('d', "[%s] url : \"%s\"", s->device.section.uid, s->device.target_url);

		/* Subscribing */
	if(mqttsubscribe(s->device.section.topic, s->device.section.qos) != MQTTCLIENT_SUCCESS)	/* Error logged, retried after a broker reconnection */
		SectionError((struct Section *)s, true);
}

/**
 * @brief Check if a string can be inserted as is in a JSON string
 *
 * As the payload comes from MQTT, it must not be able to close the JSON
 * string and inject other fields or actions in the request.
 */
static bool isJSONSafe(const char *s){
	for(; *s; s++)
		if(*s == '"' || *s == '\\' || (unsigned char)*s < 0x20)
			return false;
	return true;
}

static bool so_processAcCommand(struct Section *asec, const char *topic, char *payload ){
		/* Implementation note : here the payload is expected ... */
	struct section_AcCommand *s = (struct section_AcCommand *)asec;	/* avoid lot of casting */

	if(!mqtttokcmp(s->device.section.topic, topic, NULL)){
		if(isDisabled((struct Section *)s)){
#ifdef DEBUG
			if(cfg.debug)
				publishLog('d', "[%s] is disabled", s->device.section.uid);
#endif
			return true;
		}

		if(!s->device.target_url){	/* initCommand() failed or not done yet */
			publishLog('E', "[%s] not initialised : command ignored", s->device.section.uid);
			return true;
		}

		bool ret = true;
#ifdef LUA
		if(mod_Lua){
			if(s->device.section.funcid != LUA_REFNIL){	/* if an user function defined ? */
				mod_Lua->lockState("TAcCommand");
				mod_Lua->pushFunctionId( s->device.section.funcid );
				mod_Lua->pushString( s->device.section.uid );
				mod_Lua->pushString( s->device.section.topic );
				mod_Lua->pushString( payload );
				if(mod_Lua->exec(3, 1)){
					publishLog('E', "[%s] TaHoma Command : %s", s->device.section.uid, mod_Lua->getStringFromStack(-1));
					mod_Lua->pop(1);	/* pop error message from the stack */
				} else {
						/* TODO
						 * If a string is returned, it replace the payload
						 * If nil is returned payload is NULL
						 */
					ret = mod_Lua->getBooleanFromStack(-1);	/* Check the return code */
					mod_Lua->pop(1);
				}
				mod_Lua->unlockState("TAcCommand");
			}
		}
#endif
		/* Implementation note : starting here, the payload can be NULL due to Lua call */
	
		if(ret && payload && !isJSONSafe(payload)){
			publishLog('E', "[%s] payload rejected : '\"', '\\' and control characters are not allowed", s->device.section.uid);
			ret = false;
		} else if(ret){	/* Running the request */
				/* Literal format (macro) so that the compiler can check arguments */
#define TAHOMA_CMD_JSON \
"{\"label\":\"Marcel\"," \
"\"actions\":[" \
"{\"commands\":[" \
"{\"name\":\"%s\","				/* Command to be launched */ \
"\"parameters\":[ %c%s%c ]}],"		/* "\"arg\"" or "" if no arg*/ \
"\"deviceURL\":\"%s\"}]}"	/* url */

			if(!payload)	/* before using it */
				payload = "";

			bool num = true;	/* Numerical parameter */
			for(const char *p = payload; *p; ++p){
				if(!isdigit(*p)){
					num =  false;
					break;
				}
			}

			char bcmd[ 
				strlen(TAHOMA_CMD_JSON) +
				strlen(s->command) +
				strlen(payload) +
				strlen(s->device.url)
			+ 3 ];	/* add \"\" and \0 */

			sprintf(bcmd, TAHOMA_CMD_JSON, 
				s->command, 
				num ? ' ':'"', payload, num ? ' ':'"',
				s->device.url
			);

			struct MemoryStruct buff = EMPTY_MEMCHUNK;
			if(!callAPIDev(&s->device, NULL, bcmd, &buff)){
				if(buff.memory)	/* We're in error but a response may have been provided */
					publishLog('E', "[%s] response \"%s\"", s->device.section.uid, buff.memory);
			} else if(cfg.debug){
				if(buff.memory)	/* We're in error but a response may have been provided */
					publishLog('d', "[%s] response \"%s\"", s->device.section.uid, buff.memory);
			}

			if(buff.memory)
				freeResponse(&buff);

		} else 
			publishLog('T', "[%s] Command cancelled due to Lua function", s->device.section.uid);

		return true;	/* We processed the message */
	}

	return false;	/* Let's try with other sections */
}

static int publishCustomFiguresTaHoma(struct Section *asection){
	(void)asection;	/* unused without Lua */
#ifdef LUA
	if(mod_Lua){
		struct section_TaHoma *s = (struct section_TaHoma *)asection;

		lua_newtable(mod_Lua->L);

		lua_pushstring(mod_Lua->L, "Hostname");			/* Push the index */
		lua_pushstring(mod_Lua->L, s->hostname);	/* the value */
		lua_rawset(mod_Lua->L, -3);	/* Add it in the table */

		lua_pushstring(mod_Lua->L, "IP");			/* Push the index */
		lua_pushstring(mod_Lua->L, s->ip);	/* the value */
		lua_rawset(mod_Lua->L, -3);	/* Add it in the table */

		lua_pushstring(mod_Lua->L, "Port");			/* Push the index */
		lua_pushinteger(mod_Lua->L, s->port);	/* the value */
		lua_rawset(mod_Lua->L, -3);	/* Add it in the table */

		return 1;
	} else
#endif
	return 0;
}

#ifdef LUA
static void fillCustomDevice(struct section_Device *s){
		lua_newtable(mod_Lua->L);

		lua_pushstring(mod_Lua->L, "TaHoma");			/* Push the index */
		lua_pushstring(mod_Lua->L, s->TaHoma);	/* the value */
		lua_rawset(mod_Lua->L, -3);	/* Add it in the table */

		lua_pushstring(mod_Lua->L, "URL");			/* Push the index */
		lua_pushstring(mod_Lua->L, s->url);	/* the value */
		lua_rawset(mod_Lua->L, -3);	/* Add it in the table */
}
#endif

static int publishCustomFiguresTaHomaProbe(struct Section *asection){
	(void)asection;	/* unused without Lua */
#ifdef LUA
	if(mod_Lua){
		struct section_Probe *s = (struct section_Probe *)asection;
		fillCustomDevice(&s->device);
		return 1;
	} else
#endif
	return 0;
}

static int publishCustomFiguresTaHomaCommand(struct Section *asection){
	(void)asection;	/* unused without Lua */
#ifdef LUA
	if(mod_Lua){
		struct section_AcCommand *s = (struct section_AcCommand *)asection;

		fillCustomDevice(&s->device);

		lua_pushstring(mod_Lua->L, "Command");			/* Push the index */
		lua_pushstring(mod_Lua->L, s->command);	/* the value */
		lua_rawset(mod_Lua->L, -3);	/* Add it in the table */

		return 1;
	} else
#endif
	return 0;
}

static enum RC_readconf readconf(uint8_t mid, const char *l, struct Section **section ){
	const char *arg;

	if(!strcmp(l, "RandomizeProbes")){
		if(*section){
			publishLog('F', "RandomizeProbes can't be part of a section");
			exit(EXIT_FAILURE);
		}

		mod_TaHoma.randomize = true;

		if(cfg.verbose)
			publishLog('C', "\tProbes are randomized");

		return ACCEPTED;
	} else if((arg = striKWcmp(l,"DefaultSampleDelay="))){
		/* No need to check if we are on not inside a section :
		 * despite this directive is a top level one, it can be placed
		 * anywhere : we don't know when a section definition
		 * is over
		 */
		mod_TaHoma.defaultsampletime = strtof(arg, NULL);

		if(cfg.verbose)
			publishLog('C', "\tDefault sample time : %f", mod_TaHoma.defaultsampletime);

		return ACCEPTED;
	} else if((arg = striKWcmp(l,"*Probe="))){	/* Create a new probe */
		if(findSectionByName(arg)){
			publishLog('F', "Section '%s' is already defined", arg);
			exit(EXIT_FAILURE);
		}

		struct section_Probe *nsection = malloc(sizeof(struct section_Probe));	/* Allocate a new section */
		initSection( (struct Section *)nsection, mid, ST_PROBE, strdup(arg), "TaHomaProbe");
		nsection->device.TaHoma= NULL;
		nsection->device.url = NULL;
		nsection->States = NULL;
		nsection->device.section.postconfInit = initProbe;
		nsection->device.section.sample = mod_TaHoma.defaultsampletime;
		nsection->device.section.gend2 = gend2Probe;

		nsection->device.section.publishCustomFigures = publishCustomFiguresTaHomaProbe;
	
		if(cfg.verbose)	/* Be verbose if requested */
			publishLog('C', "\tEntering Probe section '%s' (%04x)", nsection->device.section.uid, nsection->device.section.id);

		*section = (struct Section *)nsection;	/* we're now in a section */
		return ACCEPTED;
	} else if((arg = striKWcmp(l,"*Command="))){	/* Create a new probe */
		if(findSectionByName(arg)){
			publishLog('F', "Section '%s' is already defined", arg);
			exit(EXIT_FAILURE);
		}

		struct section_AcCommand *nsection = malloc(sizeof(struct section_AcCommand));	/* Allocate a new section */
		initSection( (struct Section *)nsection, mid, ST_COMMAND, strdup(arg), "TaHomaCommand");
		nsection->command = NULL;
		nsection->device.TaHoma= NULL;
		nsection->device.url = NULL;
		nsection->device.section.postconfInit = initCommand;
		nsection->device.section.processMsg = so_processAcCommand;

		nsection->device.section.gend2 = gend2Command;
		nsection->device.section.publishCustomFigures = publishCustomFiguresTaHomaCommand;

		if(cfg.verbose)	/* Be verbose if requested */
			publishLog('C', "\tEntering Command section '%s' (%04x)", nsection->device.section.uid, nsection->device.section.id);

		*section = (struct Section *)nsection;	/* we're now in a section */
		return ACCEPTED;
	} else if((arg = striKWcmp(l,"*TaHoma="))){	/* Create a new gateway */
		if(findSectionByName(arg)){
			publishLog('F', "Section '%s' is already defined", arg);
			exit(EXIT_FAILURE);
		}

		struct section_TaHoma *nsection = malloc(sizeof(struct section_TaHoma));	/* Allocate a new section */
		initSection( (struct Section *)nsection, mid, ST_TAHOMA, strdup(arg), "TaHoma");
		nsection->hostname = NULL;
		nsection->ip = NULL;
		nsection->token = NULL;
		nsection->port = 8443;
		nsection->unsafe = false;
		nsection->maxattempts = 10;
		nsection->expectations = NULL;
		nsection->section.postconfInit = initTaHoma;
		nsection->section.sample = 60;
		nsection->section.gend2 = gend2;

		nsection->section.publishCustomFigures = publishCustomFiguresTaHoma;

		if(cfg.verbose)	/* Be verbose if requested */
			publishLog('C', "\tEntering TaHoma section '%s' (%04x)", nsection->section.uid, nsection->section.id);

		*section = (struct Section *)nsection;	/* we're now in a section */
		return ACCEPTED;
	} else if(*section && ((*section)->id & 0xff) == mid){
			/* Only directives of our own sections : the same keyword
			 * may be used by another module
			 */
		if((arg = striKWcmp(l,"TaHoma_host="))){
			acceptSectionDirective(*section, "TaHoma_host=");
			(*(struct section_TaHoma **)section)->hostname = strdup(arg);
			CHECK_ALLOC( (*(struct section_TaHoma **)section)->hostname );

			if(cfg.verbose)	/* Be verbose if requested */
				publishLog('C', "\t\tHostname : '%s'", (*(struct section_TaHoma **)section)->hostname);
			return ACCEPTED;
		} else if((arg = striKWcmp(l,"TaHoma_address="))){
			acceptSectionDirective(*section, "TaHoma_address=");
			(*(struct section_TaHoma **)section)->ip = strdup(arg);
			CHECK_ALLOC( (*(struct section_TaHoma **)section)->ip );

			if(cfg.verbose)	/* Be verbose if requested */
				publishLog('C', "\t\tAddress : '%s'", (*(struct section_TaHoma **)section)->ip);
			return ACCEPTED;
		} else if((arg = striKWcmp(l,"TaHoma_port="))){
			acceptSectionDirective(*section, "TaHoma_port=");
			long port = atol(arg);
			if(port <= 0 || port > 65535){
				publishLog('F', "[%s] TaHoma_port= : '%s' is not a valid port", (*section)->uid, arg);
				exit(EXIT_FAILURE);
			}
			(*(struct section_TaHoma **)section)->port = port;

			if(cfg.verbose)	/* Be verbose if requested */
				publishLog('C', "\t\tPort : %d", (*(struct section_TaHoma **)section)->port);
			return ACCEPTED;
		} else if((arg = striKWcmp(l,"TaHoma_maxAttempts="))){
			acceptSectionDirective(*section, "TaHoma_maxAttempts=");
			char *end;
			errno = 0;
			long v = strtol(arg, &end, 10);
			if(errno || end == arg || *end || v < 0 || v > 100000){
				publishLog('F', "[%s] TaHoma_maxAttempts= : '%s' is not a valid number of attempts", (*section)->uid, arg);
				exit(EXIT_FAILURE);
			}
			(*(struct section_TaHoma **)section)->maxattempts = (unsigned int)v;

			if(cfg.verbose){	/* Be verbose if requested */
				if(v)
					publishLog('C', "\t\tGive up after %ld connection attempts", v);
				else
					publishLog('C', "\t\tNever give up connecting");
			}
			return ACCEPTED;
		} else if((arg = striKWcmp(l,"TaHoma_token="))){
			acceptSectionDirective(*section, "TaHoma_token=");

			if(*arg == '@'){	/* Read it from a file */
				FILE *f = fopen(++arg, "r");
				if(!f){	/* Configuration error : no assert() (abort()) */
					publishLog('F', "[%s] TaHoma_token= : can't open '%s' : %s", (*section)->uid, arg, strerror(errno));
					exit(EXIT_FAILURE);
				} else {
					char *tline = NULL;
					size_t len = 0;
				
					if(getline(&tline, &len, f) != -1){
						char *c = strchr(tline, '\n');	// Remove leading CR
						if(c)
							*c = 0;

							/* Theoretically, we should use 'tline' as it is
							 * strdup() it decouples the implementation of
							 * getline() with our application.
							 */
						(*(struct section_TaHoma **)section)->token = strdup(tline);
					}

					if(tline)
						free(tline);

					fclose(f);
				}
			} else
				(*(struct section_TaHoma **)section)->token = strdup(arg);

			if(!(*(struct section_TaHoma **)section)->token){	/* Empty file or out of memory */
				publishLog('F', "[%s] TaHoma_token= : no token", (*section)->uid);
				exit(EXIT_FAILURE);
			}

			if(cfg.verbose)	/* Be verbose if requested */
				publishLog('C', "\t\tToken : ******** (%zu characters)", strlen((*(struct section_TaHoma **)section)->token));	/* never displayed */
			return ACCEPTED;
		} else if((!strcmp(l,"DontVerifySSL"))){
			acceptSectionDirective(*section, "DontVerifySSL");
			(*(struct section_TaHoma **)section)->unsafe = true;

			if(cfg.verbose)	/* Be verbose if requested */
				publishLog('C', "\t\tDon't check SSL chain (unsafe mode)");
			return ACCEPTED;
		} else if((arg = striKWcmp(l,"TaHoma="))){
			acceptSectionDirective(*section, "TaHoma=");
			(*(struct section_Probe **)section)->device.TaHoma = strdup(arg);
			CHECK_ALLOC( (*(struct section_Probe **)section)->device.TaHoma );

			if(cfg.verbose)	/* Be verbose if requested */
				publishLog('C', "\t\tTaHoma : '%s'", (*(struct section_Probe **)section)->device.TaHoma);
			return ACCEPTED;
		} else if((arg = striKWcmp(l,"Command="))){
			acceptSectionDirective(*section, "Command=");
			(*(struct section_AcCommand **)section)->command = strdup(arg);
			CHECK_ALLOC( (*(struct section_AcCommand **)section)->command );

			if(cfg.verbose)	/* Be verbose if requested */
				publishLog('C', "\t\tCommand : '%s'", (*(struct section_AcCommand **)section)->command);
			return ACCEPTED;
		} else if((arg = striKWcmp(l,"url="))){
			acceptSectionDirective(*section, "url=");
			(*(struct section_Probe **)section)->device.url = strdup(arg);
			CHECK_ALLOC( (*(struct section_Probe **)section)->device.url );

			if(cfg.verbose)	/* Be verbose if requested */
				publishLog('C', "\t\tURL : '%s'", (*(struct section_Probe **)section)->device.url);
			return ACCEPTED;
		} else if((arg = striKWcmp(l,"**State="))){	/* New state definition */
			acceptSectionDirective(*section, "**State=");

			for(struct State_definition *i = (*(struct section_Probe **)section)->States; i; i = i->next){
				if(!strcmp(i->state, arg)){
					publishLog('F', "State '%s' is already defined for '%s'", arg, (*section)->uid);
					exit(EXIT_FAILURE);
				}
			}

			struct State_definition *nstate = malloc(sizeof(struct State_definition));	/* Allocate a new state */
			CHECK_ALLOC( nstate );
			nstate->state = strdup(arg);
			CHECK_ALLOC( nstate->state );
			nstate->disabled = false;
			nstate->dontSimulate = false;
			nstate->topic = NULL;
			nstate->retained = false;
			nstate->qos = 0;
			nstate->funcname = NULL;
			nstate->funcid = LUA_REFNIL;

			if(cfg.verbose)	/* Be verbose if requested */
				publishLog('C', "\t\tEntering State '%s'", nstate->state);

			nstate->next = (*(struct section_Probe **)section)->States;
			(*(struct section_Probe **)section)->States = nstate;

			return ACCEPTED;
		} else if((arg = striKWcmp(l,"**Expect="))){	/* New state definition */
			acceptSectionDirective(*section, "**Expect=");

			for(struct Expectation_definition *i = (*(struct section_TaHoma **)section)->expectations; i; i = i->next){
				if(!strcmp(i->uid, arg)){
					publishLog('F', "Expectation '%s' is already defined for '%s'", arg, (*section)->uid);
					exit(EXIT_FAILURE);
				}
			}

			struct Expectation_definition *nstate = malloc(sizeof(struct Expectation_definition));	/* Allocate a new expectation */
			CHECK_ALLOC( nstate );

			nstate->uid = strdup(arg);
			CHECK_ALLOC( nstate->uid );
			nstate->event = NULL;
			nstate->url = NULL;
			nstate->state = NULL;
			nstate->value = NULL;
			nstate->disabled = false;
			nstate->dontSimulate = false;
			nstate->topic = NULL;
			nstate->payload = NULL;
			nstate->retained = false;
			nstate->qos = 0;
			nstate->funcname = NULL;
			nstate->funcid = LUA_REFNIL;

			if(cfg.verbose)	/* Be verbose if requested */
				publishLog('C', "\t\tEntering Expectation '%s'", nstate->uid);

			nstate->next = (*(struct section_TaHoma **)section)->expectations;
			(*(struct section_TaHoma **)section)->expectations = nstate;

			return ACCEPTED;
		} else if((*section)->id == (ST_PROBE <<8 | mod_TaHoma.module.module_index) && (*(struct section_Probe **)section)->States){
			/* Handling states' specific directives
			 * They MUST be refined here : mod_core's doesn't deal with
			 * the same structure.
			 */
			struct State_definition *state = (*(struct section_Probe **)section)->States;

			if((arg = striKWcmp(l, "state_Topic="))){
				acceptSectionDirective( *section, "state_Topic=" );

				state->topic = strdup(arg);
				CHECK_ALLOC( state->topic );

				if(cfg.verbose)
					publishLog('C', "\t\t\tTopic : '%s'", state->topic);

				return ACCEPTED;
			} else if((arg = striKWcmp(l, "state_QoS="))){
				acceptSectionDirective( *section, "state_QoS=" );

				if(strlen(arg) != 1 || *arg < '0' || *arg > '2'){
					publishLog('F', "[%s] state_QoS= : '%s' is not a valid QoS (0, 1 or 2)", (*section)->uid, arg);
					exit(EXIT_FAILURE);
				}
				state->qos = *arg - '0';

				if(cfg.verbose)
					publishLog('C', "\t\t\tQoS : %d", state->qos);

				return ACCEPTED;
			} else if((!strcmp(l,"state_Retained"))){
				acceptSectionDirective(*section, "state_Retained");
				state->retained = true;

				if(cfg.verbose)	/* Be verbose if requested */
					publishLog('C', "\t\t\tSent as retained");
				return ACCEPTED;
			} else if((!strcmp(l,"state_Disabled"))){
				acceptSectionDirective(*section, "state_Disabled");
				state->disabled = true;

				if(cfg.verbose)	/* Be verbose if requested */
					publishLog('C', "\t\t\tStarting DISABLED");
				return ACCEPTED;
			} else if((!strcmp(l,"state_DoNotSimulate"))){
				acceptSectionDirective(*section, "state_DoNotSimulate");
				state->dontSimulate = true;

				if(cfg.verbose)	/* Be verbose if requested */
					publishLog('C', "\t\t\tDISABLED if in simulation mode");
				return ACCEPTED;
#ifdef LUA
			} else if((arg = striKWcmp(l,"state_Func="))){
				acceptSectionDirective( *section, "state_Func=" );

				state->funcname = strdup(arg);
				CHECK_ALLOC( state->funcname );

				if(cfg.verbose)
					publishLog('C', "\t\t\tFunc : '%s'", state->funcname);

				return ACCEPTED;
#endif
			}
		} else if((*section)->id == (ST_TAHOMA <<8 | mod_TaHoma.module.module_index) && (*(struct section_TaHoma **)section)->expectations){
			/* Handling expectations' specific directives
			 * They MUST be refined here : mod_core's doesn't deal with
			 * the same structure.
			 */
			struct Expectation_definition *expectation = (*(struct section_TaHoma **)section)->expectations;

			if((arg = striKWcmp(l, "expect_Event="))){
				acceptSectionDirective( *section, "expect_Event=" );

				expectation->event = strdup(arg);
				CHECK_ALLOC( expectation->event );

				if(cfg.verbose)
					publishLog('C', "\t\t\tEvent's name : '%s'", expectation->event);

				return ACCEPTED;
			} else if((arg = striKWcmp(l, "expect_deviceURL="))){
				acceptSectionDirective( *section, "expect_deviceURL=" );

				expectation->url = strdup(arg);
				CHECK_ALLOC( expectation->url );

				if(cfg.verbose)
					publishLog('C', "\t\t\tDevice's URL : '%s'", expectation->url);

				return ACCEPTED;
			} else if((arg = striKWcmp(l, "expect_state="))){
				acceptSectionDirective( *section, "expect_state=" );

				expectation->state= strdup(arg);
				CHECK_ALLOC( expectation->state );

				if(cfg.verbose)
					publishLog('C', "\t\t\tState : '%s'", expectation->state);

				return ACCEPTED;
			} else if((arg = striKWcmp(l, "expect_value="))){
				acceptSectionDirective( *section, "expect_value=" );

				expectation->value= strdup(arg);
				CHECK_ALLOC( expectation->value );

				if(cfg.verbose)
					publishLog('C', "\t\t\tValue : '%s'", expectation->value);

				return ACCEPTED;
			} else if((arg = striKWcmp(l, "expect_Topic="))){
				acceptSectionDirective( *section, "expect_Topic=" );

				expectation->topic = strdup(arg);
				CHECK_ALLOC( expectation->topic );

				if(cfg.verbose)
					publishLog('C', "\t\t\tTopic : '%s'", expectation->topic);

				return ACCEPTED;
			} else if((arg = striKWcmp(l, "expect_forcePayload="))){
				acceptSectionDirective( *section, "expect_forcePayload=" );

				expectation->payload= strdup(arg);
				CHECK_ALLOC( expectation->payload );

				if(cfg.verbose)
					publishLog('C', "\t\t\tPayload : '%s'", expectation->payload);

				return ACCEPTED;
			} else if((arg = striKWcmp(l, "expect_QoS="))){
				acceptSectionDirective( *section, "expect_QoS=" );

				if(strlen(arg) != 1 || *arg < '0' || *arg > '2'){
					publishLog('F', "[%s] expect_QoS= : '%s' is not a valid QoS (0, 1 or 2)", (*section)->uid, arg);
					exit(EXIT_FAILURE);
				}
				expectation->qos = *arg - '0';

				if(cfg.verbose)
					publishLog('C', "\t\t\tQoS : %d", expectation->qos);

				return ACCEPTED;
			} else if((!strcmp(l,"expect_Retained"))){
				acceptSectionDirective(*section, "expect_Retained");
				expectation->retained = true;

				if(cfg.verbose)	/* Be verbose if requested */
					publishLog('C', "\t\t\tSent as retained");
				return ACCEPTED;
			} else if((!strcmp(l,"expect_Disabled"))){
				acceptSectionDirective(*section, "expect_Disabled");
				expectation->disabled = true;

				if(cfg.verbose)	/* Be verbose if requested */
					publishLog('C', "\t\t\tStarting DISABLED");
				return ACCEPTED;
			} else if((!strcmp(l,"expect_DoNotSimulate"))){
				acceptSectionDirective(*section, "expect_DoNotSimulate");
				expectation->dontSimulate = true;

				if(cfg.verbose)	/* Be verbose if requested */
					publishLog('C', "\t\t\tDISABLED if in simulation mode");
				return ACCEPTED;
#ifdef LUA
			} else if((arg = striKWcmp(l,"expect_Func="))){
				acceptSectionDirective( *section, "expect_Func=" );

				expectation->funcname = strdup(arg);
				CHECK_ALLOC( expectation->funcname );

				if(cfg.verbose)
					publishLog('C', "\t\t\tFunc : '%s'", expectation->funcname);

				return ACCEPTED;
#endif
			}
		}
	}

	return REJECTED;
}

static uint8_t customizePerSubSection( struct Section *section, uint8_t sec_id ){
	if(sec_id == ST_PROBE && !!((struct section_Probe *)section)->States)
		return ST_STATE;
	else if(sec_id == ST_TAHOMA && !!((struct section_TaHoma *)section)->expectations)
		return ST_EXPECTATION;
	
	return sec_id;
}

static bool acceptSDirective( uint8_t sec_id, const char *directive ){
	if(sec_id == ST_TAHOMA){
		if( !strcmp(directive, "Disabled") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "DoNotSimulate") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "TaHoma_host=") )
			return true;
		else if( !strcmp(directive, "TaHoma_address=") )
			return true;
		else if( !strcmp(directive, "TaHoma_port=") )
			return true;
		else if( !strcmp(directive, "TaHoma_token=") )
			return true;
		else if( !strcmp(directive, "TaHoma_maxAttempts=") )
			return true;
		else if( !strcmp(directive, "Timeout=") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "DontVerifySSL") )
			return true;
		else if( !strcmp(directive, "Sample=") )
			return true;
		else if( !strcmp(directive, "desc=") )
			return true;
		else if( !strcmp(directive, "ecom=") )
			return true;
		else if( !strcmp(directive, "group=") )
			return true;
		else if( !strcmp(directive, "**Expect=") )
			return true;	/* Accepted */
	} else if(sec_id == ST_PROBE){
		if( !strcmp(directive, "Disabled") )
			return true;
		else if( !strcmp(directive, "DoNotSimulate") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "Retained") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "Immediate") )
			return true;
		else if( !strcmp(directive, "Sample=") )
			return true;
		else if( !strcmp(directive, "TaHoma=") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "url=") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "Timeout=") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "desc=") )
			return true;
		else if( !strcmp(directive, "ecom=") )
			return true;
		else if( !strcmp(directive, "group=") )
			return true;
		else if( !strcmp(directive, "**State=") )
			return true;	/* Accepted */
	} else if(sec_id == ST_COMMAND){
		if( !strcmp(directive, "Disabled") )
			return true;
		else if( !strcmp(directive, "DoNotSimulate") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "TaHoma=") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "Command=") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "url=") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "Timeout=") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "Topic=") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "QoS=") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "Func=") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "desc=") )
			return true;
		else if( !strcmp(directive, "ecom=") )
			return true;
		else if( !strcmp(directive, "group=") )
			return true;
	} else if(sec_id == ST_STATE){
			/* Despite they're having same goal
			 * I need to prepend with "state_"
			 * otherwise, it will be take in account by
			 * mod_core first (and then rejected).
			 */
		if( !strcmp(directive, "state_Topic=") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "state_Retained") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "state_QoS=") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "state_Disabled") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "state_DoNotSimulate") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "state_Func=") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "**State=") )	/* To let starting a new state */
			return true;	/* Accepted */
	} else if(sec_id == ST_EXPECTATION){
			/* Despite they're having same goal
			 * I need to prepend with "expect_"
			 * otherwise, it will be take in account by
			 * mod_core first (and then rejected).
			 */
		if( !strcmp(directive, "expect_Event=") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "expect_deviceURL=") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "expect_state=") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "expect_value=") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "expect_Topic=") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "expect_forcePayload=") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "expect_Retained") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "expect_QoS=") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "expect_Disabled") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "expect_DoNotSimulate") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "expect_Func=") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "**Expect=") )
			return true;	/* Accepted */
	}

	return false;
}

static ThreadedFunctionPtr getSlaveFunction(uint8_t sid){
	if(sid == ST_PROBE)
		return processProbe;
	else if(sid == ST_TAHOMA)
		return processEvent;
	return NULL;
}

void InitModule( void ){
	initModule((struct Module *)&mod_TaHoma, "mod_TaHoma");	/* Identify the module */

		/* Initialize callbacks
		 * It's MANDATORY that all callbacks are initialised
		 */
	mod_TaHoma.module.readconf = readconf;
	mod_TaHoma.module.acceptSDirective = acceptSDirective;
	mod_TaHoma.module.customeSID = customizePerSubSection;
	mod_TaHoma.module.getSlaveFunction = getSlaveFunction;

	mod_TaHoma.randomize = false;
	mod_TaHoma.defaultsampletime = 300;

	registerModule( (struct Module *)&mod_TaHoma );	/* Register the module */

#ifdef LUA
	if(mod_Lua){ /* Is mod_Lua loaded ? */

			/* Expose shared methods */
		mod_Lua->initSectionSharedMethods(mod_Lua->L, "TaHoma");
		mod_Lua->initSectionSharedMethods(mod_Lua->L, "TaHomaProbe");
		mod_Lua->initSectionSharedMethods(mod_Lua->L, "TaHomaCommand");

#if 0
			/* Expose mod_TaHoma's own function */
		mod_Lua->exposeObjMethods(mod_Lua->L, "TaHoma", sTs);
#endif
	}
#endif

	init_Curl();
}
