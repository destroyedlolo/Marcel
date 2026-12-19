/* mod_alert/alert
 *
 * Handle Alerts
 *
 * This file is part of Marcel project and is following the same
 * license rules (see LICENSE file)
 *
 * 15/04/2023 - LF - First version
 */
#include "mod_alert.h"	/* module's own stuffs */
#include "../Marcel/MQTT_tools.h"

#include <stdlib.h>
#include <string.h>
#include <assert.h>

	/* **
	 * Alerts' management
	 * **/

/* Notez-bien : mod_alert.alerts_lock must be held */
static struct alert *findalert(const char *id){
	for(struct alert *an = (struct alert *)mod_alert.alerts.first; an; an = (struct alert *)an->node.next){
		if(!strcmp(id, an->alert))
			return an;
	}

	return NULL;
}

/*
 * Can be called from any thread (i.e. SectionError()).
 * The counter is published while holding the lock : so concurrent calls
 * can't publish an outdated value after a newer one.
 */
void sentAlertsCounter( void ){
	if(mod_alert.countertopic){
		unsigned int nbre=0;

		pthread_mutex_lock(&mod_alert.alerts_lock);

		for(struct alert *an = (struct alert *)mod_alert.alerts.first; an; an = (struct alert *)an->node.next)
			nbre++;

		if(mod_alert.considerInternalErrors){
			for(struct Section *s = sections; s; s=s->next)
				if(s->inerror)
					nbre++;
		}

		char tmsg[31];
		sprintf(tmsg, "%u", nbre);

		mqttpublishQoS(cfg.client, mod_alert.countertopic, strlen(tmsg), tmsg, 0, cfg.AlertQoS);

		pthread_mutex_unlock(&mod_alert.alerts_lock);

		publishLog('T', "Alerts counter : %u", nbre);
	}
}

bool RiseAlert(const char *id, const char *msg, bool quiet){
	pthread_mutex_lock(&mod_alert.alerts_lock);
	struct alert *an = findalert(id);

	if(!an){	/* Creating a new alert */
		an = malloc( sizeof(struct alert) );
		CHECK_ALLOC( an );
		an->alert = strdup( id );
		CHECK_ALLOC( an->alert );
		DLAdd( &mod_alert.alerts, (struct DLNode *)an );
		pthread_mutex_unlock(&mod_alert.alerts_lock);

		if(!quiet)
			publishLog('E', "[%s] New alert : %s", id, msg);

		sentAlertsCounter();
		return true;
	}
	pthread_mutex_unlock(&mod_alert.alerts_lock);
	return false;
}

bool AlertIsOver(const char *id, const char *msg, bool quiet){
	pthread_mutex_lock(&mod_alert.alerts_lock);
	struct alert *an = findalert(id);

	if(an){	/* The alert exists */
		DLRemove( &mod_alert.alerts, (struct DLNode *)an );
		pthread_mutex_unlock(&mod_alert.alerts_lock);
		free( (void *)an->alert );
		free( an );

		if(!quiet)
			publishLog('C', "[%s] Corrected : %s", id, msg);

		sentAlertsCounter();
		return true;
	}
	pthread_mutex_unlock(&mod_alert.alerts_lock);
	return false;
}

	/* **
	 * Modules'
	 * **/

void malert_postconfInit(struct Section *asec){
	struct section_alert *s = (struct section_alert *)asec;	/* avoid lot of casting */

	if(!s->section.quiet && !s->actions.url && !s->actions.cmd){
		publishLog('F', "[%s]Both 'RESTUrl=' and 'OSCmd=' are missing.", s->section.uid);
		exit(EXIT_FAILURE);
	}

	if(!s->section.quiet && !s->section.topic){
		publishLog('F', "[%s] Topic must be set. Dying ...", s->section.uid);
		exit(EXIT_FAILURE);
	}

	if(s->section.topic && mqttsubscribe(s->section.topic, alertQoS(&s->section)) != MQTTCLIENT_SUCCESS)	/* Error logged, retried after a broker reconnection */
		SectionError((struct Section *)s, true);
}

bool malert_alert_processMQTT(struct Section *asec, const char *topic, char *payload){
	struct section_alert *s = (struct section_alert *)asec;	/* avoid lot of casting */
	const char *id;

	if((id = striKWcmp(topic, "Alert/"))){	/* Legacy interface, topic hardcoded */
		if(!isDisabled((struct Section *)s)){
			if(*payload == 'S' || *payload == 's' ){	/* Rise an alert */
				if(RiseAlert(id, payload+1, s->section.quiet)){
					execOSCmd(&s->actions, (struct Section *)s, id, payload+1);
					if(*payload == 'S')
						execRest(&s->actions, (struct Section *)s, id, payload+1);
				}
			} else {	/* Alert's over */
				if(AlertIsOver(id, payload, s->section.quiet)){
					execOSCmd(&s->actions, (struct Section *)s, id, payload);
					execRest(&s->actions, (struct Section *)s, id, payload);
				}
			}
		} else if(cfg.debug)
			publishLog('d', "[%s] is disabled", s->section.uid);
		return true;
	}

	return false;
}

bool salrt_raisealert_processMQTT(struct Section *asec, const char *topic, char *payload){
	struct section_alert *s = (struct section_alert *)asec;	/* avoid lot of casting */
	const char *id;

	if(!mqtttokcmp(s->section.topic, topic, &id)){
		if(RiseAlert(id, payload, s->section.quiet)){
			execOSCmd(&s->actions, (struct Section *)s, id, payload);
			execRest(&s->actions, (struct Section *)s, id, payload);
		}
		return true;
	}

	return false;
}

bool salrt_correctalert_processMQTT(struct Section *asec, const char *topic, char *payload){
	struct section_alert *s = (struct section_alert *)asec;	/* avoid lot of casting */
	const char *id;

	if(!mqtttokcmp(s->section.topic, topic, &id)){
		if(AlertIsOver(id, payload, s->section.quiet)){
			execOSCmd(&s->actions, (struct Section *)s, id, payload);
			execRest(&s->actions, (struct Section *)s, id, payload);
		}
		return true;
	}

	return false;
}
