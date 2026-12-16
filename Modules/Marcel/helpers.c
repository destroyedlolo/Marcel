/* Helpers.c
 *
 * Utilities functions
 *
 * 30/09/2022 - Emancipate from Marcel.c
 */

#include "Marcel.h"
#include "MQTT_tools.h"

#include <string.h>
#include <stdarg.h>
#include <unistd.h>
#include <stdlib.h>
#include <assert.h>
#include <time.h>
#include <errno.h>
#include <sys/socket.h>
#include <sys/time.h>


/**
 * @brief Check if a name only contains [A-Za-z0-9_.-], accented (non ASCII)
 * characters and single spaces
 *
 * Words are separated by a single space. To stay harmless when used
 * in a shell command (%t% of OSCmd=) :
 * - no leading, trailing or double space
 * - no word starting by '-' (would be taken as an option)
 * - shell's special characters are not allowed
 * Even so, a name with spaces has to be quoted in a shell command
 * (otherwise, it is split in several arguments).
 *
 * Non ASCII characters (é, à, ç, ...) must be valid UTF-8 : they are not special
 * for the shell nor for MQTT. Control characters and the no-break space
 * (U+0080 to U+00A0) are refused.
 *
 * Character classes are tested explicitly (no isalnum()) so that the
 * result doesn't depend on the locale.
 *
 * @param name string to check
 * @return true if the name is non-empty and only made of allowed characters
 */
	/* Length of the valid UTF-8 non ASCII character starting at p
	 * (code point >= U+00A1), 0 if invalid
	 */
static int utf8CharLen(const unsigned char *p){
	unsigned int cp;
	int len;

	if(*p >= 0xC2 && *p <= 0xDF){
		cp = *p & 0x1F; len = 2;
	} else if(*p >= 0xE0 && *p <= 0xEF){
		cp = *p & 0x0F; len = 3;
	} else if(*p >= 0xF0 && *p <= 0xF4){
		cp = *p & 0x07; len = 4;
	} else	/* ASCII, continuation byte or invalid lead byte */
		return 0;

	for(int i = 1; i < len; i++){
		if((p[i] & 0xC0) != 0x80)	/* also stops on the final '\0' */
			return 0;
		cp = (cp << 6) | (p[i] & 0x3F);
	}

	if(	(len == 3 && cp < 0x800) ||		/* overlong */
		(len == 4 && (cp < 0x10000 || cp > 0x10FFFF)) ||
		(cp >= 0xD800 && cp <= 0xDFFF) ||	/* UTF-16 surrogates */
		cp <= 0xA0							/* C1 controls and no-break space */
	)
		return 0;

	return len;
}

bool isValidName(const char *name){
	if(!name || !*name)
		return false;

	if(*name == '-' || *name == ' ')
		return false;

	for(const char *p = name; *p; p++){
		if(*p == ' '){
			if(p[1] == ' ' || p[1] == '\0' || p[1] == '-')	/* double, trailing or option-like word */
				return false;
			continue;
		}

		if((unsigned char)*p >= 0x80){	/* Accented character */
			int len = utf8CharLen((const unsigned char *)p);
			if(!len)
				return false;
			p += len - 1;
			continue;
		}

		if(!(
			(*p >= 'A' && *p <= 'Z') ||
			(*p >= 'a' && *p <= 'z') ||
			(*p >= '0' && *p <= '9') ||
			*p == '_' || *p == '.' || *p == '-'
		))
			return false;
	}

	return true;
}

/**
 * @brief compares a string against a keyword
 *
 * @param s string to compare
 * @param kw keyword
 * @return remaining string if the keyword matches or NULL if not
 */
const char *striKWcmp( const char *s, const char *kw ){
	size_t klen = strlen(kw);
	if( strncasecmp(s,kw,klen) )
		return NULL;
	else
		return s+klen;
}

/**
 * @brief removes a potential LF at the end of the string
 */
char *removeLF(char *s){
	size_t l=strlen(s);
	if(l && s[--l] == '\n')
		s[l] = 0;
	return s;
}

/**
 * @brief returns the checksum of a string
 */
int chksum(const char *s){
	int h = 0;
	while(*s)
		h += *s++;
	return h;
}

/**
 * @brief Hash of a string (FNV-1a, 32 bits)
 *
 * Better spread than chksum() : used to filter incoming messages' topics,
 * which often only differ by the order of their characters.
 */
uint32_t strhash(const char *s){
	uint32_t h = 2166136261u;
	while(*s){
		h ^= (unsigned char)*s++;
		h *= 16777619u;
	}
	return h;
}

/**
 * @brief Enlarge a string and add new part
 * @param p string of the original string (NULL if a new string to allocate)
 * @param s part to add
 * @param addspace, skip the 1st character of s if p is NULL
 * @return pointer to the new string
 */

char *stradd(char *p, const char *s, bool addspace){
	if(!p)
		return(strdup(s + (addspace ? 1:0)));

	size_t asz = strlen(p);
	char *np = realloc(p, strlen(p) + strlen(s) +1);
	CHECK_ALLOC( np );
	strcpy( np+asz, s );

	return(np);
}

/**
 * @brief read a line from a file descriptor
 *
 * The result is always '\0' terminated (even in case of error) and
 * never exceeds sz bytes including this '\0' : a longer line is truncated
 * and its remaining is skipped (so the next call reads the next line).
 *
 * @param fd file descriptor to read
 * @param l buffer to store the result
 * @param sz size of the buffer
 * @return size read, -1 if error or EoF
 */
/**
 * @brief Set receive and send timeouts on a socket.
 *
 * read(), recv(), send() and write() then fail with EAGAIN / EWOULDBLOCK
 * instead of blocking forever. On Linux, connect() honours the send
 * timeout as well (it fails with EINPROGRESS).
 *
 * @param fd socket
 * @param timeout seconds
 */
void socketTimeouts(int fd, int timeout){
	struct timeval tv = { .tv_sec = timeout, .tv_usec = 0 };
	setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
	setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
}

/**
 * @brief Is errno reporting a timeout of a socket having socketTimeouts() ?
 */
bool socketTimedOut(void){
	return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINPROGRESS || errno == ETIMEDOUT;
}

ssize_t socketreadline( int fd, char *l, size_t sz){
	ssize_t s=0;
	char *p = l, c;

	if(!sz)
		return -1;
	*l = '\0';

	for(;;){
		ssize_t r = read( fd, &c, 1);

		if(r <= 0){	/* error or EOF */
			if(!r)
				errno = 0;	/* EOF is not an error : the caller can test errno */
			*p = '\0';
			return -1;
		} else if(c == '\n')
			break;
		else if((size_t)(p - l) < sz - 1){	/* Keep room for the final '\0' */
			*p++ = c;
			s++;
		}	/* otherwise, the line is too long : skip the remaining */
	}
	*p = '\0';

	return s;
}


	/* ***
	 * Periodic tasks
	 * ***/

static void addPeriod(struct timespec *t, double period){
	time_t sec = (time_t)period;
	t->tv_sec += sec;
	t->tv_nsec += (long)((period - sec) * 1e9);
	if(t->tv_nsec >= 1000000000L){
		t->tv_sec++;
		t->tv_nsec -= 1000000000L;
	}
}

/**
 * @brief Wait for the next tick of a periodic task
 *
 * The deadline is absolute (CLOCK_MONOTONIC) : processing time doesn't
 * accumulate and the period stays exact (no drift), and wall-clock changes
 * (NTP, DST, date) have no effect.
 *
 * If the deadline is already over (processing took longer than the period,
 * or the system has been suspended), the schedule is realigned on "now + period"
 * instead of trying to catch up missed ticks : in this case, the task
 * gets a full period of rest (as it used to) and never loops without pause.
 *
 * @param next deadline of the task. Must be zeroed before the 1st call :
 *	it is then initialised to the current time.
 * @param period period in seconds (fractions allowed). Nothing is done if <= 0.
 */
void waitNextTick(struct timespec *next, double period){
	if(period <= 0)
		return;

	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);

	if(!next->tv_sec && !next->tv_nsec)	/* 1st call */
		*next = now;

		/* Next deadline */
	addPeriod(next, period);

		/* Late ? Realign on now */
	if(next->tv_sec < now.tv_sec || (next->tv_sec == now.tv_sec && next->tv_nsec <= now.tv_nsec)){
		*next = now;
		addPeriod(next, period);
	}

		/* clock_nanosleep() returns the error code (it doesn't set errno) */
	while(clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, next, NULL) == EINTR);
}

	/* ***
	 * Logging
	 * ***/

/**
 * @brief Display and publish log information
 *
 * @param l Log level ('F'atal and 'E'rror goes to stderr, others to stdout)
 * @param msg Message to publish, in printf() format
 */
void publishLog( char l, const char *msg, ...){
	va_list args;

	if(cfg.verbose || l=='E' || l=='F'){
		va_start(args, msg);

		char t[ strlen(msg) + 7 ];
		sprintf(t, "*%c* %s\n", l, msg);
		vfprintf((l=='E' || l=='F')? stderr : stdout, t, args);

		va_end(args);
	}

		/* Avoid publishLog() -> mqttpublish() -> (error) publishLog() -> ... loop */
	static _Thread_local bool publishing = false;

	if(!publishing && cfg.client && MQTTClient_isConnected(cfg.client)){
		publishing = true;
		va_start(args, msg);

		char *sub;
		switch(l){
		case 'F':
			sub = "/Log/Fatal";
			break;
		case 'E':
			sub = "/Log/Error";
			break;
		case 'W':
			sub = "/Log/Warning";
			break;
		case 'I':
			sub = "/Log/Information";
			break;
		case 'R':
			sub = "/Log/Corrected";
			break;
		default :	/* Trace */
			sub = "/Log";
		}

		char tmsg[1024];	/* No simple way here to know the message size */
		char ttopic[ strlen(cfg.ClientID) + strlen(sub) + 1 ];
		sprintf(ttopic, "%s%s", cfg.ClientID, sub);
		vsnprintf(tmsg, sizeof(tmsg), msg, args);

		mqttpublishQoS( cfg.client, ttopic, strlen(tmsg), tmsg, 0,
			(l=='E' || l=='F') ? cfg.LogQoS : 0	/* Only errors : other logs may be numerous */
		);

		va_end(args);
		publishing = false;
	}
}

	/* ***
	 * Variable substitution
	 * ***/

/**
 * @brief Compute all hashes of a variables table
 *
 * @param tbl Table to work with
 */
void init_VarSubstitution( struct _VarSubstitution *tbl ){
	while(tbl->var){
		tbl->lvar = strlen(tbl->var);
		tbl->h = chksum(tbl->var);

		if(tbl->val)	/* Value already initialized */
			tbl->lval = strlen(tbl->val);

		tbl++;
	}
}

/**
 * @brief Set a variable value
 *
 * @param vars Table of variables
 * @param name Variable name's keyword
 * @param val Value to set (only it's pointer is copied)
 * @param freeval it true, free() current value
 * @return false if the variable hasn't been found
 */
bool setSubstitutionVar(struct _VarSubstitution *vars, const char *name, const char *val, bool freeval){
	int h = chksum(name);

	for(struct _VarSubstitution *tbl = vars; tbl->var; tbl++){
		if( h == tbl->h && !strcmp(name, tbl->var) ){
			if(freeval && tbl->val)
				free((void *)tbl->val);
			tbl->val = val;
			tbl->lval = strlen(val);
			return true;
		}
	}

#ifdef DEBUG
	if(cfg.debug)
		publishLog('E', "Variable '%s' not found", name);
#endif

	return false;
}

/**
 * @brief get a variable's value
 *
 * @param lookup Table of variables
 * @param name Variable name's keyword
 * @return Variable's content or NULL if not found
 */
const char *getSubstitutionVar( struct _VarSubstitution *lookup, const char *name ){
	int  h = chksum(name);

	for(struct _VarSubstitution *tbl = lookup; tbl->var; tbl++){
		if( h == tbl->h && !strcmp(name, tbl->var) )
			return tbl->val;
	}

	return NULL;
}

/**
 * @brief Replace variables found in the string by their value
 *
 * @param arg original string
 * @param lookup variables lookup tables (name, value)
 * @return malloced resulting string
 */
char *replaceVar( const char *arg, struct _VarSubstitution *lookup ){
	size_t idx, idxd, 				/* source and destination indexes */
		sz, max=strlen(arg);		/* size of allocated area and max index */

	char *s = malloc( sz=max+1 );	/* resulting string */
	CHECK_ALLOC( s );

	for(idx = idxd = 0; idx<max; idx++){
		if(arg[idx] == '%'){
			bool found=false;
			struct _VarSubstitution *t;

			for(t=lookup; t->var; t++){
				if(!strncmp(arg+idx, t->var, t->lvar)){
					sz += t->lval - t->lvar;
					s = realloc(s, sz);
					CHECK_ALLOC( s );
					strcpy(s+idxd, t->val);		/* Insert the value */
					idxd += t->lval;			/* Skip variable's content */
					idx += t->lvar-1;			/* Skip variable's name */

					found=true;
					break;
				}
			}

			if(!found)
				s[idxd++] = arg[idx];
		} else
			s[idxd++] = arg[idx];
	}

	s[idxd] = 0;
	return s;
}

