/* mod_RFXtrx
 *
 * Handle RFXtrx devices (like the RFXCom)
 *
 * This file is part of Marcel project and is following the same
 * license rules (see LICENSE file)
 *
 * 30/04/2016 - LF - First version
 * 20/08/2016 - LF - handles Disabled
 * 14/05/2023 - LF - Switch to V8's module
 * 09/12/2026 - LF - V9 : transceivers are sections, Func=, D2, split in files
 */

#ifndef MOD_RFXTRX_H
#define MOD_RFXTRX_H

/* Include shared modules definitions and utilities */
#include "../Marcel/Module.h"
#include "../Marcel/Section.h"

#include <stdint.h>
#include <stdbool.h>
#include <pthread.h>

	/* RFXCOM's SDK
	 * (only used for the communication buffer and protocol's constants)
	 */
typedef uint8_t BYTE;	/* Compatibility */
#include "RFXtrx.h"

	/* Timeouts (in seconds) */
#define RFX_INIT_TIMEOUT	10	/* Whole initialisation */
#define RFX_CMD_TIMEOUT		5	/* Acknowledge of a command */

	/* Section identifiers */
enum {
	ST_CMD = 0,	/* RTS commands */
	ST_RFXTRX	/* Transceivers */
};

struct section_RFXtrx;

struct module_RFXtrx {
	struct Module module;

	unsigned int nbr_trx;				/* Number of defined transceivers */
	struct section_RFXtrx *last_trx;	/* Last defined one : used by default if it's the only one */
	bool legacy;						/* Transceiver defined by the global RFXtrx_Port= */
};

	/* Transceiver */
struct section_RFXtrx {
	struct Section section;

	const char *port;		/* "serial" port where the RFXtrx is plugged on */
	bool ready;				/* Initialisation succeeded (protected by lock) */

	pthread_mutex_t lock;	/* One command can be sent at a time */
	RBUF buff;				/* Communication buffer (protected by lock) */
};

	/* RTS command */
struct section_RTSCmd {
	struct Section section;

	const char *trxname;		/* Transceiver to use (NULL : the only one defined) */
	struct section_RFXtrx *trx;	/* Resolved after configuration */

	uint32_t did;	/* Device ID */
	bool didset;	/* ID= has been provided */
};

extern struct module_RFXtrx mod_RFXtrx;

	/* mod_RFXtrx.c */
extern struct section_RFXtrx *findTransceiver(const char *name);

	/* RFXdevice.c */
extern void RFXtrx_postconfInit(struct Section *);
extern bool RFXtrx_sendRFY(struct section_RFXtrx *trx, uint32_t did, BYTE cmd, struct Section *req);

	/* RTSCmd.c */
extern void RTSCmd_postconfInit(struct Section *);
extern bool RTSCmd_processMQTT(struct Section *, const char *, char *);

#endif
