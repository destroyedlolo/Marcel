/* RTSCmd.c
 *
 * RTS (Somfy's RFY protocol) commands
 *
 * This file is part of Marcel project and is following the same
 * license rules (see LICENSE file)
 *
 * 09/12/2026 - LF - Extracted from mod_RFXtrx.c, Func= support
 */

#include "mod_RFXtrx.h"
#ifdef LUA
#	include "../mod_Lua/mod_Lua.h"
#endif
#include "../Marcel/MQTT_tools.h"

#include <stdlib.h>
#include <string.h>

/**
 * @brief Finalise an RTSCmd section once the whole configuration is known
 *
 * Errors here are configuration issues : they are fatal.
 */
void RTSCmd_postconfInit(struct Section *asec){
	struct section_RTSCmd *s = (struct section_RTSCmd *)asec;

	if(!s->section.topic){
		publishLog('F', "[%s] Topic must be set. Dying ...", s->section.uid);
		exit(EXIT_FAILURE);
	}

	if(!s->didset){
		publishLog('F', "[%s] ID must be set. Dying ...", s->section.uid);
		exit(EXIT_FAILURE);
	}

		/* Which transceiver to use */
	if(s->trxname){
		if(!(s->trx = findTransceiver(s->trxname))){
			publishLog('F', "[%s] RFXtrx '%s' not found. Dying ...", s->section.uid, s->trxname);
			exit(EXIT_FAILURE);
		}
	} else switch(mod_RFXtrx.nbr_trx){
	case 0:
		publishLog('F', "[%s] No RFXtrx defined. Dying ...", s->section.uid);
		exit(EXIT_FAILURE);
	case 1:
		s->trx = mod_RFXtrx.last_trx;
		break;
	default:
		publishLog('F', "[%s] RFXtrx= is needed as several transceivers are defined. Dying ...", s->section.uid);
		exit(EXIT_FAILURE);
	}

#ifdef LUA
		/* User function */
	if(mod_Lua && s->section.funcname){
		if( (s->section.funcid = mod_Lua->findUserFunc(s->section.funcname)) == LUA_REFNIL ){
			publishLog('F', "[%s] configuration error : user function \"%s\" is not defined. Dying ...", s->section.uid, s->section.funcname);
			exit(EXIT_FAILURE);
		}
	}
#endif

		/* Subscribing */
	if(MQTTClient_subscribe( cfg.client, s->section.topic, 0 ) != MQTTCLIENT_SUCCESS ){
		publishLog('F', "[%s] Can't subscribe to '%s'", s->section.uid, s->section.topic);
		exit(EXIT_FAILURE);
	}
}

/**
 * @brief Process incoming MQTT messages
 *
 * @return true if the message has been handled by this section
 */
bool RTSCmd_processMQTT(struct Section *asec, const char *topic, char *msg){
	struct section_RTSCmd *s = (struct section_RTSCmd *)asec;	/* avoid lot of casting */

	if(mqtttokcmp(s->section.topic, topic, NULL))
		return false;	/* Let's try with other sections */

	if(!s->trx)	/* postconfInit() not done yet (message received through another section's subscription) */
		return true;

	if(isDisabled((struct Section *)s)){
#ifdef DEBUG
		if(cfg.debug)
			publishLog('d', "[%s] is disabled", s->section.uid);
#endif
		return true;	/* We understood the command but nothing is done */
	}

	if(isDisabled((struct Section *)s->trx)){
		publishLog('I', "[%s] RFXtrx '%s' is disabled", s->section.uid, s->trx->section.uid);
		return true;
	}

	BYTE cmd;
	if(!strcmp(msg,"Stop") || !strcmp(msg,"My"))
		cmd = rfy_sStop;
	else if(!strcmp(msg,"Up"))
		cmd = rfy_sUp;
	else if(!strcmp(msg,"Down"))
		cmd = rfy_sDown;
	else if(!strcmp(msg,"Program"))
		cmd = rfy_sProgram;
	else {
			/* Not a technical issue : the section is not set in error */
		publishLog('E', "[%s] RTS unsupported command : '%s'", s->section.uid, msg);
		return true;
	}

#ifdef LUA
		/* Acceptance function :
		 * 	true or nothing : the command is sent
		 * 	false : the command is cancelled
		 * In case of error in the function, the command is sent anyway.
		 */
	if(mod_Lua && s->section.funcid != LUA_REFNIL){
		bool accepted = true;

		mod_Lua->lockState("RTSCmd");
		mod_Lua->pushFunctionId( s->section.funcid );
		mod_Lua->pushString( s->section.uid );
		mod_Lua->pushString( s->section.topic );
		mod_Lua->pushString( msg );
		if(mod_Lua->exec(3, 1)){
			publishLog('E', "[%s] RTSCmd : %s", s->section.uid, mod_Lua->getStringFromStack(-1));
			mod_Lua->pop(1);	/* pop error message from the stack */
		} else {
			if(lua_isboolean(mod_Lua->L, -1))	/* nil (nothing returned) means accepted */
				accepted = lua_toboolean(mod_Lua->L, -1);
			mod_Lua->pop(1);	/* Pop return code */
		}
		mod_Lua->unlockState("RTSCmd");

		if(!accepted){
			publishLog('T', "[%s] Command '%s' cancelled by user function", s->section.uid, msg);
			return true;
		}
	}
#endif

	bool ok = RFXtrx_sendRFY(s->trx, s->did, cmd, s->section.uid);
	SectionError((struct Section *)s, !ok);

	if(ok)
		publishLog('T', "[%s] '%s' (%d) command sent to %08x through '%s'", s->section.uid, msg, cmd, s->did, s->trx->section.uid);

	return true;	/* we processed the message */
}
