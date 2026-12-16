/* Marcel.h
 * 	Shared definition
 *
 * This file is part of Marcel project and is following the same
 * license rules (see LICENSE file)
 *
 * 08/07/2015	- LF - start v2.0 - make source modular
 * 20/03/2016	- LF - add named notification handling
 * 21/04/2016	- LF - add errortopic for DPD
 * 29/04/2016	- LF - add support for RFXtrx
 * 01/05/2016	- LF - Rename all DPD* as Sub*
 * 14/05/2016	- LF - add REST section
 * 07/06/2016	- LF - externalize version
 * 21/08/2016	- LF - starting v6.02, each section MUST have an ID
 * 31/08/2016	- LF - Add "keep" option
 * 01/09/2016	- LF - Add publishLog() function
 * 18/08/2018	- LF - Add absolute time to Every
 * 25/11/2018	- LF - Add safe85 to FFV
 * 09/04/2021	- LF - Add Retained
 * 	---
 * 06/09/2022	- LF - switch to v8
 */

#ifndef MARCEL_H
#define MARCEL_H

#include <stdbool.h>
#include <stdlib.h>
#include <stdint.h>
#include <sys/types.h>	/* ssize_t */
#include <time.h>
#include <MQTTClient.h> /* PAHO library needed */

/* **
 * Configuration
 *
 * A structure is not really needed but it makes the code cleaner
 * **/

#define MAXLINE 1024

extern struct Config {
	bool verbose;
	bool debug;
	bool simulate;
	bool configtest;

	bool sublast;	/* Subscribing sections are at the end */

		/* MQTT related */
	const char *Broker;		/* Broker's URL (the first one if several) */
	char **Brokers;			/* All brokers' URL, tried in order (Broker= may be repeated) */
	int nbrokers;			/* Number of Broker= */
	const char *StatusTopic;	/* Last Will topic ("online"/"offline"), NULL if not used */
	int AlertQoS;			/* Minimal QoS of alerts (AlertQoS=) */
	int NotificationQoS;	/* Minimal QoS of notifications (NotificationQoS=) */
	int LogQoS;				/* QoS of errors and fatal errors logs (LogQoS=) */
	const char *ClientID;	/* Marcel client id : must be unique among a broker clients */
	const char *User;		/* Broker's authentication (NULL if anonymous) */
	const char *Password;
	MQTTClient client;

	const char *hostname;	/* Force hostname */

	FILE *fd2;				/* We have to generate d2 documentation */
} cfg;

extern struct _VarSubstitution {
	const char *var;	/* Variable's name */
	const char *val;	/* Value */
	int h;				/* hash of the variable's name */
	size_t lvar;		/* size of the variable name (initialize to 0)*/
	size_t lval;		/* size of the value (initialize to 0)*/
} vslookup[];	/* used by both mod_core (initializing) and Marcel (command line reading) */


extern void init_VarSubstitution( struct _VarSubstitution *tbl );
extern char *replaceVar( const char *, struct _VarSubstitution *);
extern bool setSubstitutionVar(struct _VarSubstitution *vars, const char *name, const char *val, bool freeval);
extern const char *getSubstitutionVar( struct _VarSubstitution *lookup, const char *name );

	/* **
	 * Utilities
	 * **/

	/* As Lua is used in EVERY module, this pointer is defined globally.
	 * - NULL if mod_Lua is not loaded
	 * - set by mod_Lua's InitModule() : mod_Lua has to be loaded before
	 *   modules using it in their own InitModule()
	 * Its type doesn't depend on LUA (the core is built without -DLUA) :
	 * struct module_Lua's content is only known by files including mod_Lua.h
	 */
struct module_Lua;
extern struct module_Lua *mod_Lua;

	/* Let the compiler check publishLog()'s arguments as printf()'s ones
	 * (catches format strings coming from outside, like Lua's Log())
	 */
#if defined(__GNUC__) || defined(__clang__)
#	define PRINTF_LIKE(fmt, args) __attribute__((format(printf, fmt, args)))
#else
#	define PRINTF_LIKE(fmt, args)
#endif

extern void publishLog( char l, const char *msg, ...) PRINTF_LIKE(2, 3);
extern bool isValidName(const char *name);
extern const char *striKWcmp( const char *s, const char *kw );
extern char *removeLF(char *s);
extern int chksum(const char *s);
extern char *stradd(char *p, const char *s, bool addspace);
extern ssize_t socketreadline( int fd, char *l, size_t sz);
extern void waitNextTick(struct timespec *next, double period);
extern int mqttsubscribe(const char *topic, int qos);
extern uint32_t strhash(const char *);

	/* Allocation's check : nothing sensible can be done without memory.
	 * Not an assert() : it would disappear when compiled with NDEBUG.
	 */
#define CHECK_ALLOC(p) do { \
	if(!(p)){ \
		publishLog('F', "%s:%d : out of memory", __FILE__, __LINE__); \
		exit(EXIT_FAILURE); \
	} \
} while(0)
extern void socketTimeouts(int fd, int timeout);
extern bool socketTimedOut(void);

#endif

