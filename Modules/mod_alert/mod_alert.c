/* mod_alert
 *
 * Handle notification and alerting
 *
 * This file is part of Marcel project and is following the same
 * license rules (see LICENSE file)
 *
 * 05/11//2022 - LF - First version
 */

#include "mod_alert.h"	/* module's own stuffs */
#include "../Marcel/CURL_helpers.h"

#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <assert.h>

struct module_alert mod_alert;

enum {
	SA_ALERT=0,
	SA_NOTIF,
	SA_RAISE,
	SA_CORRECT
};

static enum RC_readconf readconf(uint8_t mid, const char *l, struct Section **section ){
	const char *arg;

	if((arg = striKWcmp(l,"AlertsCounterTopic="))){
		if(*section){
			publishLog('F', "AlertCounterTopic can't be part of a section");
			exit(EXIT_FAILURE);
		}

		(mod_alert.countertopic = strdup(arg));
		CHECK_ALLOC( mod_alert.countertopic );

		if(cfg.verbose)	/* Be verbose if requested */
			publishLog('C', "\tAlerts Counter's Topic set to \"%s\"", mod_alert.countertopic);

		return ACCEPTED;
	} else if((!strcmp(l,"ConsidersInternalErrors"))){
		if(*section){
			publishLog('F', "ConsidersInternalErrors can't be part of a section");
			exit(EXIT_FAILURE);
		}

		mod_alert.considerInternalErrors = true;

		if(cfg.verbose)	/* Be verbose if requested */
			publishLog('C', "\tThe amount of faulty sections are added to the counter");

		return ACCEPTED;
	} else if((!strcmp(l,"$unnamedNotification"))){
		if(findSectionByName("$unnamedNotification")){
			publishLog('F', "'$unnamedNotification' section is already defined");
			exit(EXIT_FAILURE);
		}

		struct section_unnamednotification *nsection = malloc(sizeof(struct section_unnamednotification));
		initSection( (struct Section *)nsection, mid, SA_NOTIF, "$unnamedNotification", "unnamedNotification");

		nsection->section.topic = "Notification/#";
		nsection->actions.url = NULL;
		nsection->actions.cmd = NULL;
		nsection->actions.unsafe = false;
		nsection->actions.timeout = 0;
		nsection->section.postconfInit = notif_postconfInit;
		nsection->section.processMsg = notif_unnamednotification_processMQTT;

		if(cfg.verbose)	/* Be verbose if requested */
			publishLog('C', "\tEntering $UnnamedNotification section (%04x)", nsection->section.id);

		mod_alert.current = NULL;	/* not anymore in a named */
		*section = (struct Section *)nsection;
		return ACCEPTED;
	} else if((arg = striKWcmp(l,"$namedNotification="))){
		if(arg[1]){
			publishLog('F', "[%s] \"$namedNotification=\"'s name can be only 1 character long", arg);
			exit(EXIT_FAILURE);
		}

		if(*arg == '/'){
			publishLog('F', "[%s] \"$namedNotification=\"'s name can't be a slash", arg);
			exit(EXIT_FAILURE);
		}

		if(findNamed(*arg)){
			publishLog('F', "\"$namedNotification=%c\" is already defined", *arg);
			exit(EXIT_FAILURE);
		}

		struct namednotification *nnamed = malloc(sizeof(struct namednotification));
		CHECK_ALLOC( nnamed );
		nnamed->next = mod_alert.nnotif;
		nnamed->actions.url = NULL;
		nnamed->actions.cmd = NULL;
		nnamed->actions.unsafe = false;
		nnamed->actions.timeout = 0;
		nnamed->name = *arg;
		nnamed->disabled = false;
		nnamed->dontSimulate = false;

		if(cfg.verbose)	/* Be verbose if requested */
			publishLog('C', "\tEntering $namedNotification '%c'", *arg);

		mod_alert.nnotif = nnamed;
		mod_alert.current = nnamed;
		*section = NULL;	/* not anymore in a section */
		return ACCEPTED;
	} if((!strcmp(l,"$alert"))){
		if(findSectionByName("$alert")){
			publishLog('F', "'$alert' section is already defined");
			exit(EXIT_FAILURE);
		}

		struct section_alert *nsection = malloc(sizeof(struct section_alert));
		initSection( (struct Section *)nsection, mid, SA_ALERT, "$alert", "alert");

			/* This section is processing MQTT messages */
		nsection->section.topic = "Alert/#";
		nsection->section.postconfInit = malert_postconfInit;
		nsection->section.processMsg = malert_alert_processMQTT;

			/* Module's own fields */
		nsection->actions.url = NULL;
		nsection->actions.cmd = NULL;
		nsection->actions.unsafe = false;
		nsection->actions.timeout = 0;

		if(cfg.verbose)	/* Be verbose if requested */
			publishLog('C', "\tEntering $alert section (%04x)", nsection->section.id);

		mod_alert.current = NULL;	/* not anymore in a named */
		*section = (struct Section *)nsection;
		return ACCEPTED;
	} else if((arg = striKWcmp(l,"*RaiseAlert="))){
		if(findSectionByName(arg)){
			publishLog('F', "Section '%s' is already defined", arg);
			exit(EXIT_FAILURE);
		}

		struct section_raise *nsection = malloc(sizeof(struct section_raise));
		initSection( (struct Section *)nsection, mid, SA_RAISE, strdup(arg), "RaiseAlert");		

			/* This section is processing MQTT messages */
		nsection->section.postconfInit = malert_postconfInit;	/* Subscribe */
		nsection->section.processMsg = salrt_raisealert_processMQTT;	/* Processing */

			/* Module's own fields */
		nsection->actions.url = NULL;
		nsection->actions.cmd = NULL;
		nsection->actions.unsafe = false;
		nsection->actions.timeout = 0;

		if(cfg.verbose)	/* Be verbose if requested */
			publishLog('C', "\tEntering RaiseAlert '%s' section (%04x)", nsection->section.uid ,nsection->section.id);

		mod_alert.current = NULL;	/* not anymore in a named */
		*section = (struct Section *)nsection;
		return ACCEPTED;
	} else if((arg = striKWcmp(l,"*CorrectAlert="))){
		if(findSectionByName(arg)){
			publishLog('F', "Section '%s' is already defined", arg);
			exit(EXIT_FAILURE);
		}

		struct section_raise *nsection = malloc(sizeof(struct section_correct));
		initSection( (struct Section *)nsection, mid, SA_CORRECT, strdup(arg), "CorrectAlert");		

			/* This section is processing MQTT messages */
		nsection->section.postconfInit = malert_postconfInit;	/* Subscribe */
		nsection->section.processMsg = salrt_correctalert_processMQTT;	/* Processing */

			/* Module's own fields */
		nsection->actions.url = NULL;
		nsection->actions.cmd = NULL;
		nsection->actions.unsafe = false;
		nsection->actions.timeout = 0;

		if(cfg.verbose)	/* Be verbose if requested */
			publishLog('C', "\tEntering CorrectAlert '%s' section (%04x)", nsection->section.uid ,nsection->section.id);

		mod_alert.current = NULL;	/* not anymore in a named */
		*section = (struct Section *)nsection;
		return ACCEPTED;
	} else if((!*section && mod_alert.current) || (*section && ((*section)->id & 0xff) == mid)){
			/* Only our own sections or named notifications : the same keyword
			 * may be used by another module (i.e. DontVerifySSL by mod_TaHoma).
			 * As mod_alert.current is not reset when another module's section
			 * starts, a named notification is only considered outside sections.
			 */
		struct namednotification *named = *section ? NULL : mod_alert.current;

		if((arg = striKWcmp(l,"RESTUrl="))){
			if(named){	/* Named notification */
				named->actions.url = strdup(arg);
				CHECK_ALLOC( named->actions.url );

				if(cfg.verbose)
					publishLog('C', "\t\tRESTUrl : '%s'", named->actions.url);

				return ACCEPTED;
			} else {	/* Unamed notification or alert */
				acceptSectionDirective(*section, "RESTUrl=");
				((struct section_unnamednotification *)(*section))->actions.url = strdup(arg);
				CHECK_ALLOC( ((struct section_unnamednotification *)(*section))->actions.url );

				if(cfg.verbose)
					publishLog('C', "\t\tRESTUrl : '%s'", ((struct section_unnamednotification *)(*section))->actions.url);

				return ACCEPTED;
			}
		} else	if((arg = striKWcmp(l,"OSCmd="))){
			if(named){	/* Named notification */
				named->actions.cmd = strdup(arg);
				CHECK_ALLOC( named->actions.cmd );

				if(cfg.verbose)
					publishLog('C', "\t\tOSCmd : '%s'", named->actions.cmd);

				return ACCEPTED;
			} else {	/* Unamed notification or alert */
				acceptSectionDirective(*section, "OSCmd=");
				((struct section_unnamednotification *)(*section))->actions.cmd = strdup(arg);
				CHECK_ALLOC( ((struct section_unnamednotification *)(*section))->actions.cmd );

				if(cfg.verbose)
					publishLog('C', "\t\tOSCmd : '%s'", ((struct section_unnamednotification *)(*section))->actions.cmd);

				return ACCEPTED;
			}
		} else if(!strcmp(l,"DontVerifySSL")){
			if(named)	/* Named notification */
				named->actions.unsafe = true;
			else {	/* Unamed notification or alert */
				acceptSectionDirective(*section, "DontVerifySSL");
				((struct section_unnamednotification *)(*section))->actions.unsafe = true;
			}

			if(cfg.verbose)
				publishLog('C', "\t\tDon't check REST server's SSL certificate (unsafe mode)");

			return ACCEPTED;
		} else if((arg = striKWcmp(l,"Timeout=")) && named){
				/* Sections' Timeout= is handled by mod_core */
			char *end;
			long v = strtol(arg, &end, 10);
			if(end == arg || *end || v < 1 || v > 3600){
				publishLog('F', "[%c] Timeout= : '%s' is not a valid number of seconds (1 to 3600)", named->name, arg);
				exit(EXIT_FAILURE);
			}
			named->actions.timeout = (int)v;

			if(cfg.verbose)
				publishLog('C', "\t\tTimeout : %lds", v);

			return ACCEPTED;
		} else if(!strcmp(l,"Disabled") && named){
				/* Needed as alerts/notifications are stored alone and not
				 * considered as sections.
				 */
			named->disabled = true;

			if(cfg.verbose)
				publishLog('C', "\t\tDisabled");

			return ACCEPTED;
		} else if(!strcmp(l,"DoNotSimulate") && named){
				/* Needed as alerts/notifications are stored alone and not
				 * considered as sections.
				 */
			named->dontSimulate = true;

			if(cfg.verbose)
				publishLog('C', "\t\tDisabled if in simulation mode");

			return ACCEPTED;
		}
	}
	return REJECTED;
}

static bool acceptSDirective( uint8_t sec_id, const char *directive ){
	if(sec_id == SA_NOTIF || sec_id == SA_ALERT){
		if( !strcmp(directive, "RESTUrl=") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "OSCmd=") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "DontVerifySSL") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "Timeout=") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "Disabled") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "DoNotSimulate") )
			return true;	/* Accepted */
	} else if(sec_id == SA_RAISE || sec_id == SA_CORRECT){
		if( !strcmp(directive, "RESTUrl=") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "OSCmd=") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "DontVerifySSL") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "Timeout=") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "Disabled") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "DoNotSimulate") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "Topic=") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "QoS=") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "Quiet") )
			return true;	/* Accepted */
	}

	return false;
}

/* Subscribe ONLY if named notification are used */
static void subTopic( uint8_t mid ){
	(void)mid;	/* unused : imposed by postconfInit()'s API */
	if(mod_alert.nnotif){
		mqttsubscribe("nNotification/#", cfg.NotificationQoS);	/* Errors are logged, retried after a broker reconnection */
	} else if(cfg.verbose)
		publishLog('I', "Named notification disabled");
}

static bool processMsg(const char *topic, char *payload){
	const char *arg;

	/* processing named sessions */
	if((arg = striKWcmp(topic, "nNotification/"))){	/* Mustn't include wildcard otherwise, use mqtttokcmp() */
		char *title = (char *)strchr(arg, '/');

		if(!title)
			publishLog('E', "Received named notification \"%s\" without title : ignoring", arg);
		else 
			pnNotify(arg, ++title, payload);

		return true;	/* Even if notification are unknown, we processed the message */
	}

	return false;
}

#ifdef LUA
static int amRiseAlert(lua_State *L){
	struct section_alert *s;
	const char *sname;
	uint8_t type;

	switch(lua_gettop(L)){
	case 2:
		sname = "$alert";
		type = SA_ALERT;
		break;
	case 3:
		sname = luaL_checkstring(L, 3);
		type = SA_RAISE;
		break;
	default:
		publishLog('E', "In your Lua code, RiseAlert() requires 2 or 3 arguments : title, message [,name]");
		return 0;
	}

	if(!(s = (struct section_alert *)findSectionByName(sname))){
		publishLog('E', "[%s] not defined", sname);
		return 0;
	} else if(s->section.id != (type << 8 | mod_alert.module.module_index)){
		publishLog('E', "RaiseAlert() : A section is named '%s' but it's not an %s definition", sname, type == SA_ALERT ? "alert" : "RaiseAlert");
		return 0;
	} else if(!isDisabled((struct Section *)s)){
		const char *id = luaL_checkstring(L, 1);
		const char *msg = luaL_checkstring(L, 2);
		if(RiseAlert(id, msg, s->section.quiet)){
			execOSCmd(&s->actions, (struct Section *)s, id, msg);
			if(type == SA_RAISE)
				execRest(&s->actions, (struct Section *)s, id, msg);
		}
	} else if(cfg.debug)
		publishLog('T', "Alert ignored : [%s] is disabled", sname);
	
	return 0;
}

static int amRiseAlertREST(lua_State *L){
	if(lua_gettop(L) != 2){
		publishLog('E', "In your Lua code, RiseAlertREST() requires 2 arguments : title, message");
		return 0;
	}

	struct section_alert *s = (struct section_alert *)findSectionByName("$alert");
	if(!s)
		publishLog('E', "No $alert defined");
	else if(!isDisabled((struct Section *)s)){
		const char *id = luaL_checkstring(L, 1);
		const char *msg = luaL_checkstring(L, 2);
		if(RiseAlert(id, msg, s->section.quiet)){
			execOSCmd(&s->actions, (struct Section *)s, id, msg);
			execRest(&s->actions, (struct Section *)s, id, msg);
		}
	} else if(cfg.debug)
		publishLog('T', "Alert ignored : $alert is disabled");
	
	return 0;
}

static int amClearAlert(lua_State *L){
	struct section_alert *s;
	const char *sname;
	uint8_t type;

	switch(lua_gettop(L)){
	case 1:
	case 2:
		sname = "$alert";
		type = SA_ALERT;
		break;
	case 3:
		sname = luaL_checkstring(L, 3);
		type = SA_CORRECT;
		break;
	default:
		publishLog('E', "In your Lua code, ClearAlert() requires 1 to 3 arguments : title [, message [,name]]");
		return 0;
	}

	if(!(s = (struct section_alert *)findSectionByName(sname))){
		publishLog('E', "[%s] not defined", sname);
		return 0;
	} else if(s->section.id != (type << 8 | mod_alert.module.module_index)){
		publishLog('E', "ClearAlert() : A section is named '%s' but it's not an %s definition", sname, type == SA_ALERT ? "alert" : "CorrectAlert");
		return 0;
	} else if(!isDisabled((struct Section *)s)){
		const char *id = luaL_checkstring(L, 1);
		const char *msg = lua_tostring(L, 2);
		if(AlertIsOver(id, msg, s->section.quiet)){
			execOSCmd(&s->actions, (struct Section *)s, id, msg);
			execRest(&s->actions, (struct Section *)s, id, msg);
		}
	} else if(cfg.debug)
		publishLog('T', "Alert ignored : $alert is disabled");

	return 0;
}

static int amSendAlertsCounter(lua_State *L){
	(void)L;
	sentAlertsCounter();

	return 0;
}

static int amSendNotification(lua_State *L){
	if(lua_gettop(L) != 2){
		publishLog('E', "In your Lua code, SendNotification() requires 2 arguments : title and message");
		return 0;
	}

	struct section_alert *s = (struct section_alert *)findSectionByName("$unnamedNotification");
	if(!s)
		publishLog('E', "No $unnamedNotification defined");
	else if(!isDisabled((struct Section *)s)){
		const char *id = luaL_checkstring(L, 1);
		const char *msg = luaL_checkstring(L, 2);
		execOSCmd(&s->actions, (struct Section *)s, id, msg);
	} else if(cfg.debug)
		publishLog('T', "Notification not sent : $unnamedNotification is disabled");
	
	return 0;
}

static int amSendNotificationREST(lua_State *L){
	if(lua_gettop(L) != 2){
		publishLog('E', "In your Lua code, SendNotification() requires 2 arguments : title and message");
		return 0;
	}

	struct section_alert *s = (struct section_alert *)findSectionByName("$unnamedNotification");
	if(!s)
		publishLog('E', "No $unnamedNotification defined");
	else if(!isDisabled((struct Section *)s)){
		const char *id = luaL_checkstring(L, 1);
		const char *msg = luaL_checkstring(L, 2);
		execOSCmd(&s->actions, (struct Section *)s, id, msg);
		execRest(&s->actions, (struct Section *)s, id, msg);
	} else if(cfg.debug)
		publishLog('T', "Notification not sent : $unnamedNotification is disabled");
	
	return 0;
}

static int amSendNamedNotification(lua_State *L){
	if(lua_gettop(L) != 3){
		publishLog('E', "In your Lua code, SendNamedNotification() requires 3 arguments : Alerts' names, title and message");
		return 0;
	}

	const char *names = luaL_checkstring(L, 1);
	const char *topic = luaL_checkstring(L, 2);
	const char *msg = luaL_checkstring(L, 3);
	pnNotify( names, topic, msg );
	
	return 0;

}

static int amListAlert(lua_State *L){
		/* Names are copied while holding the lock, then pushed once it is
		 * released : a Lua error (i.e. no memory) can't leave the lock held.
		 */
	pthread_mutex_lock(&mod_alert.alerts_lock);

	int n=0;
	for(struct alert *an = (struct alert *)mod_alert.alerts.first; an; an = (struct alert *)an->node.next)
		n++;

	char **names = n ? malloc(n * sizeof(char *)) : NULL;
	if(n && !names){
		pthread_mutex_unlock(&mod_alert.alerts_lock);
		return luaL_error(L, "ListAlert() : no memory");
	}

	int i=0;
	for(struct alert *an = (struct alert *)mod_alert.alerts.first; an; an = (struct alert *)an->node.next)
		names[i++] = strdup(an->alert);	/* NULL in case of error : skipped bellow */

	pthread_mutex_unlock(&mod_alert.alerts_lock);

	int pushed = 0;
	if(lua_checkstack(L, n)){	/* One result per alert : the stack has to be large enough */
		for(i=0; i<n; i++)
			if(names[i]){
				lua_pushstring(L, names[i]);
				pushed++;
			}
	}

	for(i=0; i<n; i++)
		free(names[i]);
	free(names);

	if(pushed != n)
		return luaL_error(L, "ListAlert() : not enough memory for %d alerts", n);

	return n;
}

static void pushNamedNObject(lua_State *L, struct namednotification *obj){
	struct namednotification **s = (struct namednotification **)lua_newuserdata(L, sizeof(struct namednotification *));
	if(!s)
		luaL_error(L, "No memory");

	*s = obj;

	luaL_getmetatable(L, "NamedNotification");
	lua_setmetatable(L, -2);
}

static int am_ainter(lua_State *L){
	if(mod_alert.pnotif){
		pushNamedNObject(L, mod_alert.pnotif);
		mod_alert.pnotif = mod_alert.pnotif->next;

		return 1;
	} else
		return 0;
}

static int amNNotifs(lua_State *L){
	mod_alert.pnotif = mod_alert.nnotif;

	lua_pushcclosure(L, am_ainter, 1);

	return 1;
}

static int amFNNotifs(lua_State *L){
	const char *nname = luaL_checkstring(L, 1);

	struct namednotification *s = findNamed(*nname);
	if(!s)
		return 0;

	pushNamedNObject(L, s);
	return 1;
}


static const struct luaL_Reg ModAlertLib [] = {
	{"RiseAlert", amRiseAlert},
	{"RiseAlertSMS", amRiseAlertREST},	/* compatibility only */
	{"RiseAlertREST", amRiseAlertREST},
	{"ClearAlert", amClearAlert},
	{"SendAlertsCounter", amSendAlertsCounter},
	{"SendMessage", amSendNotification},	/* compatibility only */
	{"SendNotification", amSendNotification},
	{"SendMessageSMS", amSendNotificationREST},	/* compatibility only */
	{"SendNotificationREST", amSendNotificationREST},
	{"SendNamedMessage", amSendNamedNotification},	/* compatibility only */
	{"SendNamedNotification", amSendNamedNotification},
	{"ListAlert", amListAlert},

	{"NamedNotifications", amNNotifs},
	{"FindNamedNotifications", amFNNotifs},

	{NULL, NULL}
};

static int amn_getName(lua_State *L){
	struct namednotification **s = luaL_testudata(L, 1, "NamedNotification");
	luaL_argcheck(L, s != NULL, 1, "'NamedNotification' expected");

	char name[] = { (*s)->name, 0 };
	
	lua_pushstring(L, name);

	return 1;
}

static int amn_isEnabled(lua_State *L){
	struct namednotification **s = luaL_testudata(L, 1, "NamedNotification");
	luaL_argcheck(L, s != NULL, 1, "'NamedNotification' expected");

	lua_pushboolean(L, !((*s)->disabled || ((*s)->dontSimulate && cfg.simulate)));

	return 1;
}

static const struct luaL_Reg alNamedM[] = {
	{"getName", amn_getName},
	{"isEnabled", amn_isEnabled},
	{NULL, NULL}
};

#endif

void InitModule( void ){
	initModule((struct Module *)&mod_alert, "mod_alert");

	mod_alert.module.readconf = readconf;
	mod_alert.module.acceptSDirective = acceptSDirective;
	mod_alert.module.postconfInit = subTopic;	/* Named subscription if needed */
	mod_alert.module.processMsg = processMsg;	/* Named subscription */

	mod_alert.nnotif = NULL;
	mod_alert.current = NULL;

	DLListInit(&mod_alert.alerts);
	pthread_mutex_init(&mod_alert.alerts_lock, NULL);

	mod_alert.countertopic = NULL;
	mod_alert.considerInternalErrors = false;

	mod_alert.findNamedNotificationByName = findNamed;
	mod_alert.namedNNDisable = namedNNDisable;
	mod_alert.sentAlertsCounter = sentAlertsCounter;

	registerModule( (struct Module *)&mod_alert );	/* Register the module */

#ifdef LUA
	if(mod_Lua){ /* Is mod_Lua loaded ? */

			/* Expose shared methods */
		mod_Lua->initSectionSharedMethods(mod_Lua->L, "unnamedNotification");
		mod_Lua->initSectionSharedMethods(mod_Lua->L, "alert");
		mod_Lua->initSectionSharedMethods(mod_Lua->L, "RaiseAlert");
		mod_Lua->initSectionSharedMethods(mod_Lua->L, "CorrectAlert");

			/* Expose mod_alert's own function */
		mod_Lua->exposeFunctions("mod_alert", ModAlertLib);

			/* Expose NamedNotification's own function */
		mod_Lua->exposeObjMethods(mod_Lua->L, "NamedNotification", alNamedM);
	}
#endif

	init_Curl();
}
