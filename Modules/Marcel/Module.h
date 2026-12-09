/* module.h
 * 	module managements
 *
 * This file is part of Marcel project and is following the same
 * license rules (see LICENSE file)
 *
 * 	08/09/2022 - LF - First version
 */

#ifndef MODULE_H
#define MODULE_H

#include "Marcel.h"
#include "Section.h"

	/* Modules are stored in a fixed length table. Their indexes are used
	 * to reference them is sections (which module/method is handling this section)
	 *
	 * This value may have to be increased when new modules are added to Marcel ...
	 * up to 255. 
	 */
#define MAX_MODULES	24

	/* Returned by findModuleByName() when the module is not loaded.
	 * As indexes go from 0 to MAX_MODULES-1, it can't collide with
	 * a valid index as long as MAX_MODULES <= 255.
	 */
#define MODULE_NOT_FOUND	((uint8_t)-1)

_Static_assert(MAX_MODULES <= 255, "MAX_MODULES must be <= 255 : 255 is MODULE_NOT_FOUND");

	/* Return code of readconf() callback */
enum RC_readconf {
	REJECTED = 0,	/* The module doesn't recognize the directive */
	ACCEPTED,		/* The module proceed the directive */
	SKIP_FILE		/* This configuration file has to be skipped */
};

typedef void *(*ThreadedFunctionPtr) (void *);	/* Function to call in thread */

struct Module {
	const char *name;		/* module's name */
	int h;					/* hash code for the name */
	uint8_t module_index;

	enum RC_readconf (*readconf)( uint8_t mod_id, const char *, struct Section ** );	/* is provided line apply to this module (true) */
	uint8_t (*customeSID)( struct Section *section, uint8_t sec_id );	/* Optionally urtomize section id */
	bool (*acceptSDirective)( uint8_t sec_id, const char * );	/* process a directive */
	ThreadedFunctionPtr(*getSlaveFunction)(uint8_t sid);		/* function to call to process a section */
	void (*postconfInit)(uint8_t mod_id);						/* Initialisation to be done after configuration phase */
	bool (*processMsg)(const char *, char *);					/* Process incomming MQTT messages */
};

extern uint8_t number_of_loaded_modules;
extern struct Module *modules[];

extern void acceptSectionDirective( struct Section *section, const char *directive );
extern uint8_t findModuleByName(const char *name);
extern void initModule( struct Module *, const char *name );
extern void registerModule( struct Module * );
#endif
