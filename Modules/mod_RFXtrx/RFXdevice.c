/* RFXdevice.c
 *
 * Communication with RFXtrx transceivers
 *
 * This file is part of Marcel project and is following the same
 * license rules (see LICENSE file)
 *
 * 09/12/2026 - LF - Extracted from mod_RFXtrx.c, one buffer and lock per transceiver
 */

#include "mod_RFXtrx.h"
#include "../Marcel/MQTT_tools.h"

#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#include <fcntl.h>	/* open() */
#include <unistd.h>	/* read(), write() */
#include <termios.h>
#include <poll.h>
#include <time.h>
#include <limits.h>
#include <errno.h>

	/* ***
	 * Buffer handling
	 * ***/

#ifdef DEBUG
static void dumpbuff(struct section_RFXtrx *trx){
	if(!cfg.debug)
		return;

	const BYTE *p = (const BYTE *)&trx->buff;
	size_t len = (size_t)trx->buff.ICMND.packetlength + 1;
	if(len > sizeof(trx->buff))
		len = sizeof(trx->buff);

	char hex[ sizeof(trx->buff) * 3 + 1 ];
	for(size_t i = 0; i < len; i++)
		sprintf(hex + i*3, " %02x", p[i]);

	publishLog('d', "[%s] frame :%s", trx->section.uid, hex);
}
#else
#	define dumpbuff(x)
#endif

static void clearbuff(struct section_RFXtrx *trx, int len){
	memset( &trx->buff, 0, len+1);
	trx->buff.ICMND.packetlength = len;
}

static ssize_t writeRFX(int fd, struct section_RFXtrx *trx){
	return write( fd, &trx->buff, trx->buff.ICMND.packetlength +1 );
}

	/* ***
	 * Reading with timeout
	 * ***/

/**
 * @brief Compute a deadline
 * @param deadline (out) now + delay, on CLOCK_MONOTONIC
 * @param delay in seconds
 */
static void setDeadline(struct timespec *deadline, int delay){
	clock_gettime(CLOCK_MONOTONIC, deadline);
	deadline->tv_sec += delay;
}

/**
 * @brief Wait for data to read
 *
 * Replaces the former alarm() / longjmp() : signals are process-wide and
 * SIGALRM may be delivered to any of Marcel's threads.
 *
 * @return 1 if data is available, 0 on timeout (errno = ETIMEDOUT), -1 on error
 */
static int waitReadable(int fd, const struct timespec *deadline){
	for(;;){
		struct timespec now;
		clock_gettime(CLOCK_MONOTONIC, &now);

		long long ms = (long long)(deadline->tv_sec - now.tv_sec) * 1000
			+ (deadline->tv_nsec - now.tv_nsec) / 1000000;
		if(ms <= 0){
			errno = ETIMEDOUT;
			return 0;
		}

		struct pollfd pfd = { .fd = fd, .events = POLLIN };
		int r = poll(&pfd, 1, ms > INT_MAX ? INT_MAX : (int)ms);
		if(r == -1){
			if(errno == EINTR)
				continue;
			return -1;
		}
		if(!r)
			continue;	/* the loop checks the deadline */

		if(pfd.revents & POLLIN)
			return 1;

		errno = EIO;	/* POLLERR, POLLHUP (device unplugged) or POLLNVAL */
		return -1;
	}
}

/**
 * @brief Read exactly n bytes before the deadline
 * @return true on success, false otherwise (errno set)
 */
static bool readFull(int fd, BYTE *p, size_t n, const struct timespec *deadline){
	while(n){
		if(waitReadable(fd, deadline) != 1)
			return false;

		ssize_t got = read(fd, p, n);
		if(got == -1){
			if(errno == EINTR || errno == EAGAIN)
				continue;
			return false;
		}
		if(!got){	/* End of file : the device has gone */
			errno = EIO;
			return false;
		}

		n -= got;
		p += got;
	}
	return true;
}

/**
 * @brief Read a RFXtrx message in the transceiver's buffer
 * @return message's length, 0 on error or timeout (errno set)
 */
static int readRFX(int fd, struct section_RFXtrx *trx, const struct timespec *deadline){
	if(!readFull(fd, &trx->buff.ICMND.packetlength, 1, deadline))	/* Reading msg size */
		return 0;

	if(trx->buff.ICMND.packetlength >= sizeof(trx->buff) / sizeof(BYTE) -1){	/* Doesn't fit in our buffer */
		tcflush(fd, TCIFLUSH);	/* Drop the remaining */
		errno = EMSGSIZE;
		return 0;
	}

	if(!readFull(fd, &trx->buff.ICMND.packetlength + 1, trx->buff.ICMND.packetlength, deadline))
		return 0;

	return trx->buff.ICMND.packetlength;
}

static int openRFX(struct section_RFXtrx *trx){
	return open(trx->port, O_RDWR | O_NOCTTY | O_SYNC);
}

	/* ***
	 * Transceiver initialisation
	 * ***/

/**
 * @brief Initialise a transceiver (postconfInit callback of RFXtrx sections)
 *
 * In case of failure, the transceiver is unusable and its section is
 * set in error. Commands targeting it are rejected.
 */
void RFXtrx_postconfInit(struct Section *asec){
	struct section_RFXtrx *trx = (struct section_RFXtrx *)asec;
	const char *step = "open()";

		/* Sanity check : configuration issue, so fatal */
	if(!trx->port){
		publishLog('F', "[%s] RFXtrx_Port= must be set. Dying ...", trx->section.uid);
		exit(EXIT_FAILURE);
	}

		/* No lock needed : trx->ready is false, so commands don't touch
		 * the buffer until the end of the initialisation.
		 */
	int fd;
	if((fd = openRFX(trx)) < 0)
		goto failed_noclose;

		/* Set attributes */
	struct termios tty;
	memset (&tty, 0, sizeof tty);
	step = "tcgetattr()";
	if(tcgetattr (fd, &tty))
		goto failed;
	cfsetospeed(&tty, B38400);
	cfsetispeed(&tty, B38400);
	tty.c_cflag = (tty.c_cflag & ~(CSIZE | PARENB | CSTOPB /*| CRTSCTS*/)) | CS8 | CLOCAL | CREAD;
	tty.c_iflag &= ~(IGNBRK | IXON | IXOFF | IXANY);
	tty.c_lflag = 0;
	tty.c_oflag = 0;
	step = "tcsetattr()";
	if(tcsetattr(fd, TCSANOW, &tty))
		goto failed;

	struct timespec deadline;
	setDeadline(&deadline, RFX_INIT_TIMEOUT);	/* The initialisation has to be done within 10s */

	clearbuff(trx, 0x0d);	/* Sending reset */
	dumpbuff(trx);
	step = "reset write()";
	if(writeRFX(fd, trx) == -1)
		goto failed;
	publishLog('T', "[%s] RFXtrx reset sent", trx->section.uid);
	sleep(1);
	tcflush( fd, TCIFLUSH );	/* Clear input buffer */

	clearbuff(trx, 0x0d);	/* Get Status command */
	trx->buff.ICMND.packettype = pTypeInterfaceControl;
	trx->buff.ICMND.subtype = sTypeInterfaceCommand;
	trx->buff.ICMND.seqnbr = 1;
	trx->buff.ICMND.cmnd = cmdSTATUS;
	dumpbuff(trx);
	step = "GET STATUS write()";
	if(writeRFX(fd, trx) == -1)
		goto failed;
	publishLog('T', "[%s] RFXtrx GET STATUS sent", trx->section.uid);

	step = "Reading status";
	if(!readRFX(fd, trx, &deadline))
		goto failed;
	dumpbuff(trx);

	clearbuff(trx, 0x0d);	/* Start command */
	trx->buff.ICMND.packettype = pTypeInterfaceControl;
	trx->buff.ICMND.subtype = sTypeInterfaceCommand;
	trx->buff.ICMND.seqnbr = 2;
	trx->buff.ICMND.cmnd = sTypeRecStarted;
	dumpbuff(trx);
	step = "START write()";
	if(writeRFX(fd, trx) == -1)
		goto failed;
	publishLog('T', "[%s] RFXtrx START COMMAND sent", trx->section.uid);

	step = "Reading START status";
	if(!readRFX(fd, trx, &deadline))
		goto failed;
	dumpbuff(trx);

	close(fd);

	pthread_mutex_lock(&trx->lock);
	trx->ready = true;
	pthread_mutex_unlock(&trx->lock);

	SectionError((struct Section *)trx, false);
	return;

failed:
	{
		int err = errno;	/* close() may change it */
		close(fd);
		errno = err;
	}
failed_noclose:
	publishLog('E', "[%s] RFX %s : %s", trx->section.uid, step, strerror(errno));
	publishLog('F', "[%s] RFXtrx disabled", trx->section.uid);
	SectionError((struct Section *)trx, true);
}

	/* ***
	 * Commands
	 * ***/

/**
 * @brief Send a RFY (RTS) command
 *
 * @param trx transceiver to use
 * @param did device ID
 * @param cmd command (rfy_s???)
 * @param req requesting section (for logging and timeout)
 * @return true if the command has been acknowledged by the transceiver
 */
bool RFXtrx_sendRFY(struct section_RFXtrx *trx, uint32_t did, BYTE cmd, struct Section *req){
	bool ok = false;
	const char *uid = req->uid;

	pthread_mutex_lock( &trx->lock );

	if(!trx->ready){
		publishLog('E', "[%s] RFXtrx '%s' is not available", uid, trx->section.uid);
		pthread_mutex_unlock( &trx->lock );
		return false;
	}

	int fd;
	if((fd = openRFX(trx)) < 0){
		publishLog('E', "[%s] RFX open() : %s", uid, strerror(errno));
		pthread_mutex_unlock( &trx->lock );
		return false;
	}

	clearbuff(trx, 0x0c);
	trx->buff.RFY.packettype = pTypeRFY;
	trx->buff.RFY.subtype = sTypeRFY;
	trx->buff.RFY.seqnbr = 0;
	trx->buff.RFY.id1 = did >> 24;
	trx->buff.RFY.id2 = (did >> 16) & 0xff;
	trx->buff.RFY.id3 = (did >> 8) & 0xff;
	trx->buff.RFY.unitcode = did & 0xff;
	trx->buff.RFY.cmnd = cmd;
	dumpbuff(trx);

	int timeout = sectionTimeout(req, RFX_CMD_TIMEOUT);
	struct timespec deadline;
	setDeadline(&deadline, timeout);	/* Never block MQTT's thread forever */

	if(writeRFX(fd, trx) == -1)
		publishLog('E', "[%s] RFX Cmd write() : %s", uid, strerror(errno));
	else if(!readRFX(fd, trx, &deadline)){
		if(errno == ETIMEDOUT)
			SectionTimeout(req, true, "RFXtrx '%s' not acknowledging (timeout after %ds)", trx->section.uid, timeout);
		else
			publishLog('E', "[%s] RFX Reading status : %s", uid, strerror(errno));
	} else {
		dumpbuff(trx);
		SectionTimeoutOver(req);
		ok = true;
	}

	close(fd);
	pthread_mutex_unlock( &trx->lock );

	return ok;
}
