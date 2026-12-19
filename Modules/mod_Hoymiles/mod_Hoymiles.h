/* mod_Hoymiles
 *
 * Compute figures from Hoymiles' inverters "quick" data
 *
 * This file is part of Marcel project and is following the same
 * license rules (see LICENSE file)
 *
 */

#ifndef MOD_HOYMILES_H
#define MOD_HOYMILES_H

#include "../Marcel/Module.h"
#include "../Marcel/Section.h"

struct module_hoymiles {
	struct Module module;
};

	/* A computed figure, published on its own topic */
struct hm_output {
	const char *topic;	/* NULL : not published */
	int qos;
};

struct section_hoymiles {
	struct Section section;

	struct hm_output efficiency;		/* grid_on_p / sys_pv_p (%) */
	struct hm_output power;				/* sys_plug_p (W) */
	struct hm_output selfsufficiency;	/* sys_pv_p / sys_load_p (%) */
};

#endif
