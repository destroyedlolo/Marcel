/* Marcel's core module
 *
 * This file is part of Marcel project and is following the same
 * license rules (see LICENSE file)
 *
 * 	08/09/2022 - LF - First version
 */

#include "mod_core.h"

#include <stddef.h>
#include <sys/types.h>
#include <unistd.h>
#include <assert.h>
#include <dlfcn.h>
#include <stdlib.h>

#include <stdio.h>
#include <string.h>

	/* ***
	 * Lookup table to applicate on all configuration files
	 * ***/

struct _VarSubstitution vslookup[] = {	/* other fields are initialised by init_VarSubstitution() */
	{ .var = "%ClientID%", .val = NULL },
	{ .var = "%Hostname%", .val = NULL },
	{ .var = NULL }
};


	/* This module is the only one having configuration stored in
	 * "cfg" and not inside its own structure.
	 * Because it's dealing with configuration used globally in Marcel's
	 */
struct module_Core {
	struct Module module;
} mod_Core;

static enum RC_readconf mc_readconf(uint8_t mid, const char *l, struct Section **section ){
	(void)mid;	/* unused : imposed by readconf()'s API */
	const char *arg;

	if((arg = striKWcmp(l,"ClientID="))){
		if(*section){
			publishLog('F', "ClientID= can't be part of a section");
			exit(EXIT_FAILURE);
		}

/* assert() not needed when using replaceVar()
	assert(( cfg.ClientID = strdup( arg ) ));
*/
		cfg.ClientID = replaceVar(arg, vslookup);

		setSubstitutionVar(vslookup, "%ClientID%", cfg.ClientID, true);
		if(cfg.verbose)
			publishLog('C', "\tMQTT Client ID : '%s'", cfg.ClientID);
		return ACCEPTED;
	} else if((arg = striKWcmp(l,"Broker="))){
		if(*section){
			publishLog('F', "Broker= can't be part of a section");
			exit(EXIT_FAILURE);
		}

		char **n = realloc(cfg.Brokers, (cfg.nbrokers + 1) * sizeof(char *));
		char *b = strdup( arg );
		if(!n || !b){
			publishLog('F', "Broker= : out of memory");
			exit(EXIT_FAILURE);
		}
		cfg.Brokers = n;
		cfg.Brokers[cfg.nbrokers++] = b;
		cfg.Broker = cfg.Brokers[0];	/* The first one is the main broker */

		if(cfg.verbose)
			publishLog('C', "\tBroker : '%s'%s", b, cfg.nbrokers > 1 ? " (fallback)" : "");
		return ACCEPTED;
	} else if((arg = striKWcmp(l,"AlertQoS=")) || (arg = striKWcmp(l,"NotificationQoS=")) || (arg = striKWcmp(l,"LogQoS="))){
		const char *what = (*l == 'A' || *l == 'a') ? "AlertQoS=" : (*l == 'N' || *l == 'n') ? "NotificationQoS=" : "LogQoS=";
		int *target = (*l == 'A' || *l == 'a') ? &cfg.AlertQoS : (*l == 'N' || *l == 'n') ? &cfg.NotificationQoS : &cfg.LogQoS;

		if(*section){
			publishLog('F', "%s can't be part of a section", what);
			exit(EXIT_FAILURE);
		}
		if(strlen(arg) != 1 || *arg < '0' || *arg > '2'){
			publishLog('F', "%s '%s' is not a valid QoS (0, 1 or 2)", what, arg);
			exit(EXIT_FAILURE);
		}

		*target = *arg - '0';

		if(cfg.verbose)
			publishLog('C', "\t%s %c", what, *arg);
		return ACCEPTED;
	} else if((arg = striKWcmp(l,"StatusTopic="))){
		if(*section){
			publishLog('F', "StatusTopic= can't be part of a section");
			exit(EXIT_FAILURE);
		}

		cfg.StatusTopic = strdup( arg );
		CHECK_ALLOC( cfg.StatusTopic );
		if(cfg.verbose)
			publishLog('C', "\tStatus topic (Last Will) : '%s'", cfg.StatusTopic);
		return ACCEPTED;
	} else if((arg = striKWcmp(l,"User="))){
		if(*section){
			publishLog('F', "User= can't be part of a section");
			exit(EXIT_FAILURE);
		}

		cfg.User = strdup( arg );
		CHECK_ALLOC( cfg.User );
		if(cfg.verbose)
			publishLog('C', "\tBroker's user : '%s'", cfg.User);
		return ACCEPTED;
	} else if((arg = striKWcmp(l,"Password="))){
		if(*section){
			publishLog('F', "Password= can't be part of a section");
			exit(EXIT_FAILURE);
		}

		cfg.Password = strdup( arg );
		CHECK_ALLOC( cfg.Password );
		if(cfg.verbose)
			publishLog('C', "\tBroker's password : ********");	/* never displayed */
		return ACCEPTED;
	} else if(!strcmp(l,"Simulation")){
		cfg.simulate = true;
		if(cfg.verbose)
			publishLog('C', "\tRunning in Simulation mode");
		return ACCEPTED;
	} else if((arg = striKWcmp(l,"LoadModule="))){
		void *pgh;
		char t[strlen(PLUGIN_DIR) + strlen(arg) + 2];
		void (*func)(void);

		if(*section){
			publishLog('F', "LoadModule= can't be part of a section");
			exit(EXIT_FAILURE);
		}

		sprintf(t, "%s/%s", PLUGIN_DIR, arg);

		if(cfg.verbose)
			publishLog('C', "\tLoading module '%s'", cfg.debug ? t : arg);

		if(!(pgh = dlopen(t, RTLD_LAZY))){
			publishLog('F', "Can't load plug-in : %s\n", dlerror());
			exit(EXIT_FAILURE);
		}
		dlerror(); /* Clear any existing error */

		if(!(func = dlsym( pgh, "InitModule" ))){
			publishLog('F', "Can't find plug-in init function : %s\n", dlerror());
			exit(EXIT_FAILURE);
		}
		(*func)();

		return ACCEPTED;
	} else if((arg = striKWcmp(l,"Needs="))){
		if(*section){
			publishLog('F', "Needs= can't be part of a section");
			exit(EXIT_FAILURE);
		}

		if(findModuleByName(arg) == MODULE_NOT_FOUND){
#ifdef DEBUG
			if(cfg.debug)
				publishLog('C', "\tConfiguration file ignored : '%s' plug-in not loaded", arg);
#endif
			return SKIP_FILE;
		}
		return ACCEPTED;

	} else if(!strcmp(l, "SubLast")){
			if(cfg.verbose)
				publishLog('C', "\tSubscription topics are grouped at the end");
			
			cfg.sublast = true;
			return ACCEPTED;
			

		/* ***************
		 * 	Here starting section's shared directives
		 * ***************/

	} else if(*section){
		if(!strcmp(l, "Disabled")){
			acceptSectionDirective( *section, l);

			(*section)->disabled = true;

			if(cfg.verbose)
				publishLog('C', "\t\tStarting DISABLED");

			return ACCEPTED;
		} else if(!strcmp(l, "DoNotSimulate")){
			acceptSectionDirective( *section, l);

			(*section)->dontSimulate = true;

			if(cfg.verbose)
				publishLog('C', "\t\tDISABLED if in simulation mode");

			return ACCEPTED;
		} else if(!strcmp(l, "Quiet")){
			acceptSectionDirective( *section, l);

			(*section)->quiet = true;

			if(cfg.verbose)
				publishLog('C', "\t\tStarting QUIET");

			return ACCEPTED;
		} else if((arg = striKWcmp(l, "Sample="))){
			acceptSectionDirective( *section, "Sample=" );

			(*section)->sample = atof(arg);

			if(cfg.verbose)
				publishLog('C', "\t\tSample time : %lf", (*section)->sample);

			return ACCEPTED;
		} else if((arg = striKWcmp(l, "Topic="))){
			acceptSectionDirective( *section, "Topic=" );

			(*section)->topic = strdup(arg);
			CHECK_ALLOC( (*section)->topic );

			if(cfg.verbose)
				publishLog('C', "\t\tTopic : '%s'", (*section)->topic);

			return ACCEPTED;
		} else if((arg = striKWcmp(l, "QoS="))){
			acceptSectionDirective( *section, "QoS=" );

			if(strlen(arg) != 1 || *arg < '0' || *arg > '2'){
				publishLog('F', "[%s] QoS= : '%s' is not a valid QoS (0, 1 or 2)", (*section)->uid, arg);
				exit(EXIT_FAILURE);
			}
			(*section)->qos = *arg - '0';

			if(cfg.verbose)
				publishLog('C', "\t\tQoS : %d", (*section)->qos);

			return ACCEPTED;
		} else if((arg = striKWcmp(l, "Timeout="))){
			acceptSectionDirective( *section, "Timeout=" );

			char *end;
			long v = strtol(arg, &end, 10);
			if(end == arg || *end || v < 1 || v > 3600){
				publishLog('F', "[%s] Timeout= : '%s' is not a valid number of seconds (1 to 3600)", (*section)->uid, arg);
				exit(EXIT_FAILURE);
			}
			(*section)->timeout = (int)v;

			if(cfg.verbose)
				publishLog('C', "\t\tTimeout : %lds", v);

			return ACCEPTED;
		} else if(!strcmp(l, "Retained")){
			acceptSectionDirective( *section, l );

			(*section)->retained = true;

			if(cfg.verbose)
				publishLog('C', "\t\tSent as retained");

			return ACCEPTED;
		} else if(!strcmp(l, "Immediate")){
			acceptSectionDirective( *section, l );

			(*section)->immediate = true;

			if(cfg.verbose)
				publishLog('C', "\t\tRun immediately");

			return ACCEPTED;
		} else if(!strcmp(l, "Keep")){
			acceptSectionDirective( *section, l );

			(*section)->keep = true;

			if(cfg.verbose)
				publishLog('C', "\t\tKeep");

			return ACCEPTED;
		} else if((arg = striKWcmp(l, "desc="))){
			acceptSectionDirective( *section, "desc=" );

			(*section)->desc = strdup(arg);
			CHECK_ALLOC( (*section)->desc );

			if(cfg.verbose)
				publishLog('C', "\t\tDescription : \"%s\"", (*section)->desc);

			return ACCEPTED;
		} else if((arg = striKWcmp(l, "ecom="))){
			acceptSectionDirective( *section, "ecom=" );

			(*section)->ecom= strdup(arg);
			CHECK_ALLOC( (*section)->ecom );

			if(cfg.verbose)
				publishLog('C', "\t\tEmbedded comment: \"%s\"", (*section)->ecom);

			return ACCEPTED;
		} else if((arg = striKWcmp(l, "group="))){
			acceptSectionDirective( *section, "group=" );

			(*section)->group= strdup(arg);
			CHECK_ALLOC( (*section)->group );

			if(cfg.verbose)
				publishLog('C', "\t\tGroup : \"%s\"", (*section)->group);

			return ACCEPTED;
		}
	}

	return REJECTED;
}

void init_module_core(){
	initModule((struct Module *)&mod_Core, "mod_core");
	mod_Core.module.readconf = mc_readconf;
	registerModule( (struct Module *)&mod_Core );

		/* initialize substitution variables */
	setSubstitutionVar(vslookup, "%Hostname%", cfg.hostname, false);

	char t[256];
	snprintf(t, 255, "Marcel.%x.%s", getpid(), cfg.hostname);

		/* Default values */
	
	cfg.ClientID = strdup(t);
	CHECK_ALLOC( cfg.ClientID );
	cfg.Broker = "tcp://localhost:1883";
	cfg.Brokers = NULL;
	cfg.nbrokers = 0;
	cfg.StatusTopic = NULL;
	cfg.AlertQoS = cfg.NotificationQoS = cfg.LogQoS = 0;
	cfg.User = NULL;
	cfg.Password = NULL;
	cfg.client = NULL;

		/* init vslookup */
	setSubstitutionVar(vslookup, "%ClientID%", cfg.ClientID, false);

#ifdef DEBUG
	if(cfg.debug)
		printf("*d* default ClientID : '%s'\n", cfg.ClientID);
#endif
}
