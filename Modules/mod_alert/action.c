/* mod_alert/action
 *
 * Actions related to notifications
 *
 * This file is part of Marcel project and is following the same
 * license rules (see LICENSE file)
 *
 * 23/11//2022 - LF - First version
 */

#include "mod_alert.h"	/* module's own stuffs */

#include <stdlib.h>
#include <curl/curl.h>
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <time.h>
#include <unistd.h>
#include <sys/wait.h>

	/* The REST server's response is not needed */
static size_t discardResponse(void *ptr, size_t size, size_t nmemb, void *userdata){
	(void)ptr; (void)userdata;
	return size * nmemb;
}

	/* Timeout to apply to an action */
static int actionTimeout(const struct actions *a, struct Section *sec){
	if(sec)
		return sectionTimeout(sec, ALERT_TIMEOUT);
	return a->timeout ? a->timeout : ALERT_TIMEOUT;
}

	/* Report a timeout.
	 * No alert is raised : it would be handled by mod_alert itself, so
	 * would loop. The section is set in error (counted by
	 * ConsidersInternalErrors).
	 */
static void actionTimedOut(struct Section *sec, const char *what, const char *id, int timeout){
	if(sec)
		SectionTimeout(sec, false, "%s for '%s' : timeout after %ds", what, id, timeout);
	else
		publishLog('E', "%s for '%s' : timeout after %ds", what, id, timeout);
}

static long long msLeft(const struct timespec *deadline){
	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	return (long long)(deadline->tv_sec - now.tv_sec) * 1000
		+ (deadline->tv_nsec - now.tv_nsec) / 1000000;
}

/**
 * @brief Run a shell command, the message being provided on its stdin.
 *
 * The command is killed (with all its children) if it doesn't end
 * within the timeout.
 *
 * @return true if the command ended in time
 */
static bool runCommand(const char *tcmd, const char *msg, int timeout){
	int pfd[2];
	if(pipe(pfd)){
		publishLog('E', "OSCmd : pipe() : %s", strerror(errno));
		return true;	/* not a timeout */
	}

	pid_t pid = fork();
	if(pid == -1){
		publishLog('E', "OSCmd : fork() : %s", strerror(errno));
		close(pfd[0]);
		close(pfd[1]);
		return true;	/* not a timeout */
	}

	if(!pid){	/* Child : only async-signal-safe calls */
		setpgid(0, 0);	/* own process group, to kill its children as well */
		signal(SIGPIPE, SIG_DFL);	/* ignored by Marcel */
		dup2(pfd[0], STDIN_FILENO);
		close(pfd[0]);
		close(pfd[1]);
		execl("/bin/sh", "sh", "-c", tcmd, (char *)NULL);
		_exit(127);
	}

		/* Parent */
	setpgid(pid, pid);	/* avoid a race with the child's setpgid() */
	close(pfd[0]);

	struct timespec deadline;
	clock_gettime(CLOCK_MONOTONIC, &deadline);
	deadline.tv_sec += timeout;

		/* Provide the message without blocking : the command may not read it */
	fcntl(pfd[1], F_SETFL, O_NONBLOCK);
	const char *p = msg ? msg : "(empty)";
	size_t left = strlen(p);
	while(left){
		ssize_t w = write(pfd[1], p, left);
		if(w > 0){
			p += w;
			left -= w;
		} else if(w == -1 && errno == EAGAIN){
			long long ms = msLeft(&deadline);
			if(ms <= 0)
				break;
			struct pollfd wfd = { .fd = pfd[1], .events = POLLOUT };
			poll(&wfd, 1, ms > 100 ? 100 : (int)ms);
		} else if(w == -1 && errno == EINTR)
			continue;
		else	/* EPIPE : the command doesn't read its input */
			break;
	}
	close(pfd[1]);

		/* Wait for its end */
	for(;;){
		int status;
		pid_t r = waitpid(pid, &status, WNOHANG);
		if(r == pid || (r == -1 && errno != EINTR))
			return true;

		if(msLeft(&deadline) <= 0){
			kill(-pid, SIGKILL);	/* the whole process group */
			while(waitpid(pid, &status, 0) == -1 && errno == EINTR);
			return false;
		}

		struct timespec ts = { 0, 50 * 1000000L };	/* 50 ms */
		nanosleep(&ts, NULL);
	}
}

void execOSCmd(const struct actions *a, struct Section *sec, const char *id, const char *msg){
	const char *cmd = a->cmd;
	const char *p = cmd;
	size_t nbre=0;	/* # of %t% in the string */

	if(!p)
		return;

	if(strstr(cmd, "%t%") && !isValidName(id)){
		publishLog('E', "OSCmd : invalid title \"%s\" (allowed : [A-Za-z0-9_.-], accented characters and single spaces, no word starting by '-')", id);
		return;
	}

	while((p = strstr(p, "%t%"))){
		nbre++;
		p += 3;	/* add '%t%' length */
	}

	char tcmd[ strlen(cmd) + nbre*strlen(id) + 1 ];
	char *d = tcmd;
	p = cmd;

	while(*p){
		if(*p =='%' && !strncmp(p, "%t%",3)){
			for(const char *s = id; *s; s++)
				if(*s =='"')
					*d++ = '\'';
				else
					*d++ = *s;
			p += 3;
		} else
			*d++ = *p++;
	}
	*d = 0;

	int timeout = actionTimeout(a, sec);
	if(runCommand(tcmd, msg, timeout)){
		if(sec)
			SectionTimeoutOver(sec);
	} else
		actionTimedOut(sec, "OSCmd", id, timeout);
}

/**
 * @brief Call a REST web service
 *
 * @param a actions : url (%t% and %m% are replaced by the title and the message),
 * 	unsafe (if true, the server's SSL certificate is not verified : DontVerifySSL)
 * @param sec section (NULL for named notifications)
 */
void execRest(const struct actions *a, struct Section *sec, const char *title, const char *msg){
	const char *url = a->url;
	bool unsafe = a->unsafe;

	if(!url)
		return;

	CURL *curl;

	if((curl = curl_easy_init())){
			/* Calculate the number of replacement to do */
		size_t nbrem = 0, nbret = 0;
		const char *p = url;
		while((p = strstr(p, "%m%"))){	/* Messages */
			nbrem++;
			p += 3;	/* add '%m%' length */
		}

		p = url;
		while((p = strstr(p, "%t%"))){	/* Title */
			nbret++;
			p += 3;	/* add '%t%' length */
		}

		CURLcode res;
		char *etitle;
		char *emsg = msg ? curl_easy_escape(curl,msg,0) : NULL;

		char aurl[ strlen(url) + 
			nbrem * (emsg ? strlen(emsg) : strlen("(empty)")) +
			nbret * strlen( etitle=curl_easy_escape(curl,title,0) ) + 1
		];

		char *d = aurl;
		p = url;

		while(*p){
			const char *what = NULL;

			if(*p =='%'){	/* Is it a token to replace ? */
				if(!strncmp(p, "%t%",3))
					what = etitle;
				else if(!strncmp(p, "%m%",3))
					what = emsg ? emsg : "(empty)";
			}

			if(what){	/* we got a token */
				for(const char *s = what; *s; s++)
					if(*s =='"')
						*d++ = '\'';
					else
						*d++ = *s;
				p += 3;
			} else	/* not a token ... copying */
				*d++ = *p++;
		}
		*d = 0;

		curl_free(emsg);
		curl_free(etitle);

		curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, discardResponse);	/* avoid curl response to be outputted on STDOUT */
		curl_easy_setopt(curl, CURLOPT_URL, aurl);
		if(unsafe){	/* DontVerifySSL : certificate not verified */
			curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);
			curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L);
		}	/* otherwise, curl's default : verified */

		int timeout = actionTimeout(a, sec);
		curl_easy_setopt(curl, CURLOPT_TIMEOUT, (long)timeout);	/* Never block forever */
		curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);

		if((res = curl_easy_perform(curl)) == CURLE_OPERATION_TIMEDOUT)
			actionTimedOut(sec, "RESTUrl", title, timeout);
		else if(res != CURLE_OK)
			publishLog('E', "RESTUrl : %s", curl_easy_strerror(res));
		else if(sec)
			SectionTimeoutOver(sec);

		curl_easy_cleanup(curl);
	}
}

