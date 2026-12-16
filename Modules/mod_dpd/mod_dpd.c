/* mod_dpd.h
 *
 * 	Dead Publisher Detector
 * 	Publish a message if a figure doesn't come on time
 *
 * This file is part of Marcel project and is following the same
 * license rules (see LICENSE file)
 *
 * 06/10/2022 - LF - Migrated to v8
 */

#include "mod_dpd.h"
#include "../Marcel/MQTT_tools.h"

#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <assert.h>
#include <sys/select.h>
#include <sys/eventfd.h>
#include <errno.h>

static struct module_dpd mod_dpd;

enum {
	SD_DPD = 0
};

static int publishCustomFiguresDPD(struct Section *asection){
	(void)asection;	/* unused without Lua */
#ifdef LUA
	if(mod_Lua){
		struct section_dpd *s = (struct section_dpd *)asection;

		lua_newtable(mod_Lua->L);

		lua_pushstring(mod_Lua->L, "Topic");			/* Push the index */
		lua_pushstring(mod_Lua->L, s->section.topic);	/* the value */
		lua_rawset(mod_Lua->L, -3);	/* Add it in the table */

		lua_pushstring(mod_Lua->L, "Timeout");			/* Push the index */
		lua_pushnumber(mod_Lua->L, s->section.sample);	/* the value */
		lua_rawset(mod_Lua->L, -3);	/* Add it in the table */

		lua_pushstring(mod_Lua->L, "NotificationTopic");			/* Push the index */
		lua_pushstring(mod_Lua->L, s->notiftopic);	/* the value */
		lua_rawset(mod_Lua->L, -3);	/* Add it in the table */

		lua_pushstring(mod_Lua->L, "Error state");			/* Push the index */
		lua_pushboolean(mod_Lua->L, s->dpdinerror);	/* the value */
		lua_rawset(mod_Lua->L, -3);	/* Add it in the table */

		return 1;
	} else
#endif
	return 0;
}

static bool sd_processDPD(struct Section *asec, const char *topic, char *payload){
	(void)payload;	/* only used with Lua */
	struct section_dpd *s = (struct section_dpd *)asec;

	if(!mqtttokcmp(s->section.topic, topic, NULL)){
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
				mod_Lua->lockState("DPD");
				mod_Lua->pushFunctionId( s->section.funcid );
				mod_Lua->pushString( s->section.uid );
				mod_Lua->pushString( s->section.topic );
				mod_Lua->pushString( payload );
				if(mod_Lua->exec(3, 1)){
					publishLog('E', "[%s] DPD : %s", s->section.uid, mod_Lua->getStringFromStack(-1));
					mod_Lua->pop(1);	/* pop error message from the stack */
				} else {
					ret = mod_Lua->getBooleanFromStack(-1);	/* Check the return code */
					mod_Lua->pop(1);	/* Pop return code */
				}
				mod_Lua->unlockState("DPD");
			}
		}
#endif

		if(ret){
			uint64_t v = 1;
			if(write( s->rcv, &v, sizeof(v) ) == -1)	/* Signaling */
				publishLog('E', "[%s] eventfd to signal message reception : %s", s->section.uid, strerror( errno ));
		}
		return true;
	}
	return false;	/* Let's try with other sections */
}

static void *processDPD(void *asec){
	struct section_dpd *s = (struct section_dpd *)asec;	/* avoid lot of casting */

		/* Sanity checks */
	if(!s->section.topic){
		publishLog('F', "[%s] Topic must be set. Dying ...", s->section.uid);
		SectionError((struct Section *)s, true);
		pthread_exit(0);
	}

	if(!s->section.sample &&!s->section.funcname){
		publishLog('F', "[%s] sample time and function can't be both NULL", s->section.uid);
		SectionError((struct Section *)s, true);
		pthread_exit(0);
	}

#ifdef LUA
		/* User function */
	if(mod_Lua){
		if(s->section.funcname){	/* if an user function defined ? */
			if( (s->section.funcid = mod_Lua->findUserFunc(s->section.funcname)) == LUA_REFNIL ){
				publishLog('E', "[%s] configuration error : user function \"%s\" is not defined. This thread is dying.", s->section.uid, s->section.funcname);
				SectionError((struct Section *)s, true);
				pthread_exit(NULL);
			}
		}
	}
#endif

		/* watchdog */
	struct timespec ts, *uts;
	if(s->section.sample){
		ts.tv_sec = (time_t)s->section.sample;
		ts.tv_nsec = 0;

		uts = &ts;
	} else
		uts = NULL;


		/* Subscribe */	
	if(mqttsubscribe(s->section.topic, s->section.qos) != MQTTCLIENT_SUCCESS)	/* Error logged, retried after a broker reconnection */
		SectionError((struct Section *)s, true);

		/* processing loop */
	for(;;){
		fd_set rfds;
		FD_ZERO( &rfds );
		FD_SET( s->rcv, &rfds );

		switch( pselect( s->rcv+1, &rfds, NULL, NULL, uts, NULL ) ){
		case -1:	/* Error */
			if(errno == EINTR)	/* Interrupted by a signal : not an error */
				continue;

				/* The eventfd is kept opened : see readconf() */
			publishLog(s->section.keep ? 'E' : 'F', "[%s] pselect() : %s", s->section.uid, strerror(errno));
			if(s->section.keep){
				sleep(1);
				continue;
			} else {
				SectionError((struct Section *)s, true);
				pthread_exit(0);
			}
		case 0:	/* Timeout */
			if(isDisabled((struct Section *)s)){
#ifdef DEBUG
				if(cfg.debug)
					publishLog('d', "[%s] Alerting is disabled", s->section.uid);
#endif
			} else {
				publishLog('T', "timeout for DPD '%s'", s->section.uid);
				if(!s->dpdinerror){	/* Entering in error condition */
						/* Literal format (macro) so that the compiler can check arguments */
#define DPD_MSG_INFO "%s data received after %d seconds"
					char msg[ sizeof(DPD_MSG_INFO) + 16 ];	/* Some room for 'No' and number of seconds */
					if(!s->notiftopic){		/* No notification topic defined : sending an alert */
						char topic[strlen(s->section.uid) + 7]; /* "Alert/" + 1 */
						strcpy( topic, "Alert/" );
						strcat( topic, s->section.uid );
						int msg_len = snprintf( msg, sizeof(msg), DPD_MSG_INFO, "SNo", (int)s->section.sample );
						if(msg_len >= (int)sizeof(msg))	/* truncated (can't happen) */
							msg_len = sizeof(msg) - 1;
						if( mqttpublishQoS( cfg.client, topic, msg_len, msg, 0, alertQoS(&s->section) ) == MQTTCLIENT_SUCCESS )
							s->dpdinerror = true;	/* otherwise let a chance for next run */
					} else {	/* Sending to custom topic */
						char topic[ strlen(s->notiftopic) + strlen(s->section.uid) + 2];	/* + '/' + 0 */
						sprintf( topic, "%s/%s", s->notiftopic, s->section.uid );
						int msg_len = snprintf( msg, sizeof(msg), DPD_MSG_INFO, "No", (int)s->section.sample );
						if(msg_len >= (int)sizeof(msg))	/* truncated (can't happen) */
							msg_len = sizeof(msg) - 1;
						if( mqttpublishQoS( cfg.client, topic, msg_len, msg, 0, notificationQoS(&s->section) ) == MQTTCLIENT_SUCCESS )
							s->dpdinerror = true;	/* otherwise let a chance for next run */
					}

					publishLog('T', "Alert raises for DPD '%s'", s->section.uid);
				}
			}
			break;
		default: {	/* got some data */
				uint64_t v;

				if(read(s->rcv, &v, sizeof( uint64_t )) == -1)
					publishLog('E', "[%s] eventfd() : %s - reading notification", s->section.uid, strerror(errno));

				if(isDisabled((struct Section *)s)){
#ifdef DEBUG
					if(cfg.debug)
						publishLog('d', "[%s] Disabled", s->section.uid);
#endif
				} else {
					if(s->dpdinerror){	/* Exiting error condition */
						if(!s->notiftopic){		/* No notification topic defined : sending an alert */
							char topic[strlen(s->section.uid) + 7]; /* "Alert/" + 1 */
							strcpy( topic, "Alert/" );
							strcat( topic, s->section.uid );
							if( mqttpublishQoS( cfg.client, topic, 1, "E", 0, alertQoS(&s->section) ) == MQTTCLIENT_SUCCESS )
								s->dpdinerror = false;
						} else {	/* Error topic defined */
							char topic[ strlen(s->notiftopic) + strlen(s->section.uid) + 2];	/* + '/' + 0 */
								/* I duno if it's really needed to have a writable payload,
								 * but anyway, it's safer as per API prototypes
								 */
							const char *msg_info = "Data received : issue corrected";
							size_t msglen = strlen(msg_info);
							char tmsg[ msglen+1 ];
							strcpy( tmsg, msg_info );

							sprintf( topic, "%s/%s", s->notiftopic, s->section.uid );
							if( mqttpublishQoS( cfg.client, topic, msglen, tmsg, 0, notificationQoS(&s->section) ) == MQTTCLIENT_SUCCESS )
								s->dpdinerror = false;

						}
						publishLog('T', "Alert corrected for DPD '%s'", s->section.uid);
					}
				}
			}
			break;
		}
	}

	pthread_exit(0);	/* The eventfd is kept opened : see readconf() */
}

static enum RC_readconf readconf(uint8_t mid, const char *l, struct Section **section ){
	const char *arg;

	if((arg = striKWcmp(l,"*DPD="))){
		if(findSectionByName(arg)){
			publishLog('F', "Section '%s' is already defined", arg);
			exit(EXIT_FAILURE);
		}

		struct section_dpd *nsection = malloc(sizeof(struct section_dpd));
		initSection( (struct Section *)nsection, mid, SD_DPD, strdup(arg), "DPD");

		nsection->section.publishCustomFigures = publishCustomFiguresDPD;
		nsection->notiftopic = NULL;
			/* The eventfd is created here and not in the section's thread
			 * as messages may arrive before the thread is running.
			 * It is never closed : sd_processDPD() may write to it at any time
			 * and a closed descriptor number could be reused by another file.
			 */
		if(( nsection->rcv = eventfd( 0, EFD_CLOEXEC )) == -1 ){	/* not inherited by OSCmd's children */
			publishLog('F', "[%s] eventfd() : %s", nsection->section.uid, strerror(errno));
			exit(EXIT_FAILURE);
		}
		nsection->dpdinerror = false;

		nsection->section.processMsg = sd_processDPD;	/* process incoming messages */

		if(cfg.verbose)	/* Be verbose if requested */
			publishLog('C', "\tEntering DPD section '%s' (%04x)", nsection->section.uid, nsection->section.id);

		*section = (struct Section *)nsection;
		return ACCEPTED;
	} else if(*section){
		if((arg = striKWcmp(l,"Timeout="))){
			acceptSectionDirective(*section, "Timeout=");
			(*section)->sample = atof(arg);

			if(cfg.verbose)
				publishLog('C', "\t\tTimeout : %lf", (*section)->sample);

			return ACCEPTED;			
		} else if((arg = striKWcmp(l,"NotificationTopic="))){
			acceptSectionDirective(*section, "NotificationTopic=");
			((struct section_dpd *)(*section))->notiftopic = strdup(arg);
			CHECK_ALLOC( ((struct section_dpd *)(*section))->notiftopic );

			if(cfg.verbose)
				publishLog('C', "\t\tNotification Topic : '%s'", ((struct section_dpd *)(*section))->notiftopic);

			return ACCEPTED;			
		}
	}

	return REJECTED;
}

static bool md_acceptSDirective( uint8_t sec_id, const char *directive ){
	if(sec_id == SD_DPD){
		if( !strcmp(directive, "Disabled") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "DoNotSimulate") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "Keep") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "Topic=") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "QoS=") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "Func=") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "Sample=") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "Timeout=") )
			return true;	/* Accepted */
		else if( !strcmp(directive, "NotificationTopic=") )
			return true;	/* Accepted */
	}

	return false;
}

static ThreadedFunctionPtr md_getSlaveFunction(uint8_t sid){
	if(sid == SD_DPD)
		return processDPD;

	/* No slave for Echo : it will process incoming messages */
	return NULL;
}

#ifdef LUA
static int md_inError(lua_State *L){
	struct section_dpd **s = luaL_testudata(L, 1, "DPD");
	luaL_argcheck(L, s != NULL, 1, "'DPD' expected");

	lua_pushboolean(mod_Lua->L, (*s)->dpdinerror);

	return 1;
}

static const struct luaL_Reg mdM[] = {
	{"inError", md_inError},
	{NULL, NULL}
};
#endif

void InitModule( void ){
	initModule((struct Module *)&mod_dpd, "mod_dpd");

	mod_dpd.module.readconf = readconf;
	mod_dpd.module.acceptSDirective = md_acceptSDirective;
	mod_dpd.module.getSlaveFunction = md_getSlaveFunction;

	registerModule( (struct Module *)&mod_dpd );	/* Register the module */

#ifdef LUA
	if(mod_Lua){ /* Is mod_Lua loaded ? */

			/* Expose shared methods */
		mod_Lua->initSectionSharedMethods(mod_Lua->L, "DPD");

			/* Expose mod_dpd's own function */
		mod_Lua->exposeObjMethods(mod_Lua->L, "DPD", mdM);
	}
#endif
}
