/* mod_owm
 *
 * Weather forecast using OpenWeatherMap
 *  
 * This file is part of Marcel project and is following the same
 * license rules (see LICENSE file)
 *
 * 03/11/2022 - LF - Move to V8
 */

#ifndef MOD_OWM_H
#define MOD_OWM_H

#include "../Marcel/Module.h"

#define OWM_TIMEOUT 30	/* Default timeout of API calls (seconds) */
#include "../Marcel/Section.h"

/* Custom structure to store module's configuration */
struct module_owm {
	struct Module module;

	const char *apikey;
};

extern struct module_owm mod_owm;

/* Section identifiers */
enum {
	SM_DAILY= 0,
	SM_3H
};

struct section_OWMQuery {
	struct Section section;

	const char *city;	/* CityName,Country (mandatory) */
	const char *units;	/* metric (default), imperial or Standard */
	const char *lang;	/* Language (almost) */
};

#define DEFAULT_WEATHER_SAMPLE 600

extern int convWCode(int code, int dayornight);
extern void *processWFDaily(void *);
extern void *processWF3H(void *);

	/* Publish "value" (vfmt, ...) to topic already in l[0..lm-2].
	 * l is MAXLINE long. Topic or value too long -> error logged, nothing published.
	 */
extern void owmPublish(struct Section *sec, char *l, int lm, const char *vfmt, ...) PRINTF_LIKE(4,5);
#endif
