/*
 * Marcel
 *	A daemon to publish smart home data to MQTT broker and rise alert
 *	if needed.
 *
 *	Copyright 2015-2022 Laurent Faillie
 *
 *		Marcel is covered by
 *		Creative Commons Attribution-NonCommercial 3.0 License
 *      (http://creativecommons.org/licenses/by-nc/3.0/) 
 *      Consequently, you're free to use if for personal or non-profit usage,
 *      professional or commercial usage REQUIRES a commercial licence.
 *  
 *      Marcel is distributed in the hope that it will be useful,
 *      but WITHOUT ANY WARRANTY; without even the implied warranty of
 *      MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 *
 *	18/05/2015	- LF start of development (inspired from TeleInfod)
 *	20/05/2015	- LF - v1.0 - "file float value" working
 *	25/05/2015	- LF - v1.1 - Adding "Freebox"
 *	28/05/2015	- LF - v1.2 - Adding UPS
 *				-------
 *	08/07/2015	- LF - start v2.0 - make source modular
 *	21/07/2015	- LF - v2.1 - secure non-NULL MQTT payload
 *	26/07/2015	- LF - v2.2 - Add ConnectionLostIsFatal
 *	27/07/2015	- LF - v2.3 - Add ClientID to avoid connection loss during my tests
 *				-------
 *	07/07/2015	- LF - switch v3.0 - Add Lua user function in DPD
 *	09/08/2015	- LF - 3.1 - Add mutex to avoid parallel subscription which seems
 *					trashing broker connection
 *	09/08/2015	- LF - 3.2 - all subscriptions are done in the main thread as it seems 
 *					paho is not thread safe.
 *	07/09/2015	- LF - 3.3 - Adding Every tasks.
 *				-------
 *	06/10/2015	- LF - switch to v4.0 - curl can be used in several "section"
 *	29/10/2015	- LF - 4.1 - Add meteo forcast
 *	29/11/2015	- LF - 4.2 - Correct meteo forcast icon
 *	31/01/2016	- LF - 4.3 - Add AlertCommand
 *	04/02/2016	- LF - 4.4 - Alert can send only a mail
 *	24/02/2016	- LF - 4.5 - Add Notifications
 *	20/03/2016	- LF - 4.6 - Add named notifications
 *							- Can work without sections (Marcel acts as alerting relay)
 *	29/04/2016	- LF - 4.7 - Add RFXtrx support
 *	01/05/2016	- LF - 		DPD* replaced by Sub*
 *	14/05/2016	- LF - 4.10 - Add REST section
 *				-------
 *	06/09/2022	- LF - switch to v8
 */
#include "Marcel.h"
#include "MQTT_tools.h"
#include "Version.h"

#include "Module.h"
#include "Section.h"
#include "mod_core.h"

#include <unistd.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include <errno.h>
#include <libgen.h>
#include <dirent.h>
#include <sys/stat.h>
#include <signal.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <ctype.h>

struct Config cfg;

struct module_Lua *mod_Lua = NULL;	/* see Marcel.h */

	/* ***
	 * Read configuration directory
	 * ***/

static void read_configuration( const char *, uint8_t );

static void process_conffile(const char *fch, uint8_t level){
	FILE *f;
	char l[MAXLINE];
	struct Section *sec = NULL;	/* Section's definition can't be spread among files */

	if(cfg.verbose){
		char tab[level*4+1];
		*tab = 0;
		for(uint8_t i=0; i<level; ++i)
			strcat(tab, "--\t");

		publishLog('C', "%sReading configuration file : '%s'", tab, fch);
	}

	if(!(f=fopen(fch, "r"))){
		publishLog('F', "%s : %s", fch, strerror( errno ));
		exit(EXIT_FAILURE);
	}

	while(fgets(l, MAXLINE, f)){
		char *line = l;

		while(isspace(*line))
			++line;

		if(*line == '#' || *line == '\n' || !*line)
			continue;

		line = replaceVar(removeLF(line), vslookup);

			/* Local configuration */
		const char *arg;
		if((arg = striKWcmp(line,"Include="))){	/* line : leading spaces removed, variables substituted */
			if(cfg.verbose)
				publishLog('C', "\tIncluding directory '%s'", arg);

				/* keep the cwd */
			char *cwd = realpath(".", NULL);
			if(!cwd){
				perror("current directory");
				exit( EXIT_FAILURE );
			}

#if DEBUG
			if(cfg.debug){
				printf("*d* current directory : %s\n", cwd);
				printf("*d* reading config from : %s\n", arg);
			}
#endif

			if(chdir(arg)){	/* go to configuration directory */
				perror(arg);
				exit( EXIT_FAILURE );
			}

			read_configuration(arg, level+1);

#if DEBUG
			if(cfg.debug)
				printf("*d* Leaving : %s\n", arg);
#endif

			if(chdir(cwd)){
				perror(cwd);
				exit( EXIT_FAILURE );
			}
			free(cwd);
			free(line);	/* arg was pointing in it */
		} else {
			/* Ask each module if it knows this configuration */
			enum RC_readconf rc = REJECTED;
			for(unsigned int i=0; i<number_of_loaded_modules; ++i){
				if(!modules[i]->readconf)
					continue;

				rc = modules[i]->readconf(i, line, &sec);
				if(rc == ACCEPTED || rc == SKIP_FILE)
					break;
			}

			if(rc == REJECTED){
				publishLog('F', "'%s' is not recognized by any loaded module or outside section", line);
				exit( EXIT_FAILURE );
			}

			free(line);

			if(rc == SKIP_FILE)	/* remaining of the file is ignored */
				break;
		}
	}

	fclose(f);
}

static int acceptfile(const struct dirent *entry){
#ifdef DT_REG
	if(entry->d_type != DT_REG){
#	ifdef DEBUG
		if(cfg.debug && *entry->d_name != '.')
			publishLog('I', "'%s' is not a regular and so, is ignored", entry->d_name);
#	endif
		return false;
	}
#else
#	warning("scandir() doesn't identify file type, directory are not ignored")
#endif
	if(!strcasecmp(entry->d_name, "README.md"))
		return 0;
	return(*entry->d_name != '.');	/* ignore dot files */
}

static void read_configuration( const char *dir, uint8_t level ){
	int n;	/* read and sort files */
	struct dirent **namelist;

	if((n = scandir(".", &namelist, acceptfile, alphasort)) < 0){
		perror(dir);
		exit( EXIT_FAILURE );
	}

	for(int i=0; i<n; ++i)
		process_conffile(namelist[i]->d_name, level);

		/* Cleanup */
	while(n--)
		free(namelist[n]);

	free(namelist);

}

	/*
	 * Broker related functions
	 */

	/* @brief receive a message
	 *
	 * Notez-bien : only straight strings are supported for topic and payload
	 */
static int msgarrived(void *actx, char *topic, int tlen, MQTTClient_message *msg){
	(void)actx;	/* unused : imposed by paho's API */
	(void)tlen;

		/* format payload
		 * - copied as paho's buffer has no room for the final '\0'
		 * - on the heap : on the stack, a large message (MQTT allows up to
		 *   256 MB) would overflow the thread's stack. The size of the messages
		 *   has to be limited at broker level (see README).
		 */
	if(msg->payloadlen < 0){	/* Can't happen, but ... */
		MQTTClient_freeMessage(&msg);
		MQTTClient_free(topic);
		return 1;
	}

	char *payload = malloc((size_t)msg->payloadlen + 1);
	if(!payload){
		publishLog('E', "Message on '%s' ignored : no memory for %d bytes", topic, msg->payloadlen);

		MQTTClient_freeMessage(&msg);
		MQTTClient_free(topic);
		return 1;	/* Processed : otherwise, paho would redeliver it */
	}
	memcpy(payload, msg->payload, msg->payloadlen);
	payload[msg->payloadlen] = 0;

#ifdef DEBUG
	if(cfg.debug)
		publishLog('T', "message arrival (topic : '%s', msg : '%s')", topic, payload);
#endif

		/* looks for a sections that is accepting MQTT's messages */
	uint32_t th = strhash(topic);
	for(struct Section *s = sections; s; s = s->next){
		if(s->processMsg){
			if(s->topicfilter && s->topich != th)	/* Can't be for this section */
				continue;
			if(s->processMsg(s, topic, payload))	/* true if message processed */
				break;
		} else if(cfg.sublast)
			break;
	}

	for(unsigned int i=0; i<number_of_loaded_modules; ++i){
		if(modules[i]->processMsg)
			modules[i]->processMsg(topic, payload);
	}

		/* Clean messages */
	free(payload);
	MQTTClient_freeMessage(&msg);
	MQTTClient_free(topic);
	return 1;
}

	/* ***
	 * Broker connection
	 *
	 * In case of connection lost, the main thread reconnects
	 * (forever, every BROKER_RETRY_DELAY seconds) and subscribes again
	 * to all topics (the session is clean).
	 * ***/

#define BROKER_RETRY_DELAY 10	/* seconds */
#define WAKE_CONNLOST 0xff		/* byte sent through sigpipe when the connection is lost */

static int sigpipe[2] = { -1, -1 };	/* Wakes up the main thread : signal number or WAKE_CONNLOST */
static MQTTClient_connectOptions conn_opts = MQTTClient_connectOptions_initializer;
static MQTTClient_willOptions will_opts = MQTTClient_willOptions_initializer;

	/* Status published to StatusTopic= (retained, QoS 1) :
	 * "offline" is left to the broker as Last Will (published if Marcel
	 * vanishes without disconnecting) and published before a clean
	 * disconnection.
	 */
#define STATUS_ONLINE "online"
#define STATUS_OFFLINE "offline"

	/* Brokers for logs : "url" or "url (+n fallback)" */
static const char *brokersLabel(void){
	static char label[MAXLINE];
	if(cfg.nbrokers < 2)
		return cfg.Broker;
	snprintf(label, sizeof(label), "%s (+%d fallback)", cfg.Broker, cfg.nbrokers - 1);
	return label;
}

static void publishStatus(const char *status){
	if(cfg.StatusTopic)
		mqttpublishQoS(cfg.client, cfg.StatusTopic, strlen(status), (void *)status, 1, 1);
}

	/* Subscribed topics, to subscribe again after a reconnection */
static struct subscription {
	struct subscription *next;
	char *topic;
	int qos;
} *subscriptions = NULL;
static pthread_mutex_t subscriptions_lock = PTHREAD_MUTEX_INITIALIZER;

/**
 * @brief Subscribe to a topic and remember it (it will be subscribed again
 * after a broker reconnection, even if this subscription fails).
 *
 * @param topic topic to subscribe to
 * @param qos requested QoS (the broker may grant a lower one)
 * @return MQTTCLIENT_SUCCESS or paho's error code
 */
int mqttsubscribe(const char *topic, int qos){
	struct subscription *n = malloc(sizeof(struct subscription));
	if(n)
		n->topic = strdup(topic);	/* Not inside assert() : it would disappear with NDEBUG */
	if(!n || !n->topic){
		publishLog('F', "mqttsubscribe() : out of memory");
		exit(EXIT_FAILURE);
	}

	pthread_mutex_lock(&subscriptions_lock);
	n->qos = qos;
	n->next = subscriptions;
	subscriptions = n;
	int err = MQTTClient_subscribe(cfg.client, topic, qos);
	pthread_mutex_unlock(&subscriptions_lock);

	if(err != MQTTCLIENT_SUCCESS)
		publishLog('E', "Can't subscribe to '%s' : %s", topic, MQTTClient_strerror(err));

	return err;
}

static void resubscribe(void){
	pthread_mutex_lock(&subscriptions_lock);
	for(struct subscription *s = subscriptions; s; s = s->next){
		int err = MQTTClient_subscribe(cfg.client, s->topic, s->qos);
		if(err != MQTTCLIENT_SUCCESS)
			publishLog('E', "Can't subscribe again to '%s' : %s", s->topic, MQTTClient_strerror(err));
	}
	pthread_mutex_unlock(&subscriptions_lock);
}

static void connlost(void *ctx, char *cause){	/* Called by paho's thread */
	(void)ctx;	/* unused : imposed by paho's API */
	publishLog('E', "Broker connection lost due to %s", cause ? cause : "unknown reason");

	unsigned char c = WAKE_CONNLOST;
	if(write(sigpipe[1], &c, 1) == -1){}	/* the main thread reconnects */
}

	/* Wait for a wake up byte (signal or connection lost) at most timeout ms
	 * (-1 : forever)
	 * <- the byte or -1 on timeout
	 */
static int waitWakeUp(int timeout){
	struct pollfd pfd = { .fd = sigpipe[0], .events = POLLIN };
	int r;
	while((r = poll(&pfd, 1, timeout)) == -1 && errno == EINTR);
	if(r <= 0)
		return -1;

	unsigned char c;
	if(read(sigpipe[0], &c, 1) != 1)
		return -1;
	return c;
}

/**
 * @brief Connect to the broker.
 *
 * At startup, any failure is fatal (Marcel can't do anything without its broker).
 * After a connection lost, everything is retried forever.
 *
 * Exits if a termination signal is received while waiting.
 */
static void brokerConnect(bool startup){
	for(unsigned int attempt = 1;; ++attempt){
		int err = MQTTClient_connect( cfg.client, &conn_opts);
		const char *msg;

		switch(err){
		case MQTTCLIENT_SUCCESS :
			{
				const char *uri = conn_opts.returned.serverURI ? conn_opts.returned.serverURI : cfg.Broker;
				if(attempt > 1)
					publishLog('W', "[%s] Connected after %u attempts", uri, attempt);
				else if(cfg.nbrokers > 1)
					publishLog('I', "[%s] Connected", uri);
			}
			publishStatus(STATUS_ONLINE);
			return;
		case 1 : msg = "Unacceptable protocol version"; break;
		case 2 : msg = "Identifier rejected"; break;
		case 3 : msg = "Server unavailable"; break;
		case 4 : msg = "Bad user name or password"; break;
		case 5 : msg = "Not authorized"; break;
		case MQTTCLIENT_BAD_STRUCTURE :
			publishLog('F', "Header / Library mismatch : recompilation is needed !");
			exit(EXIT_FAILURE);
		default : msg = MQTTClient_strerror(err);
		}

		if(startup){
			publishLog('F', "[%s] Unable to connect : %s", brokersLabel(), msg);
			exit(EXIT_FAILURE);
		}

		publishLog('E', "[%s] Unable to connect : %s (attempt %u). Retrying in %ds", brokersLabel(), msg, attempt, BROKER_RETRY_DELAY);

		int c = waitWakeUp(BROKER_RETRY_DELAY * 1000);
		if(c >= 0 && c != WAKE_CONNLOST){
			publishLog('W', "Signal %d received : exiting", c);
			exit(EXIT_SUCCESS);
		}
	}
}

static void brkcleaning(void){	/* Clean broker stuffs */
	if(MQTTClient_isConnected(cfg.client))
		publishStatus(STATUS_OFFLINE);	/* No Last Will on a clean disconnection */
	MQTTClient_disconnect(cfg.client, 10000);	/* 10s for the grace period */
	MQTTClient_destroy(&cfg.client);
}

	/* Termination signals
	 *
	 * exit() is not async-signal-safe : the handler only wakes up the
	 * main thread through a pipe (write() is safe), which then exits
	 * normally (so atexit() handlers are called : broker disconnection, ...).
	 * It works whatever the thread receiving the signal.
	 * Signals are not blocked (sigwait()) as the signal mask would be
	 * inherited by OSCmd='s commands.
	 */
static void handleTerm(int na){
	int saved = errno;	/* the handler must not change errno */
	unsigned char c = (unsigned char)na;
	if(write(sigpipe[1], &c, 1) == -1){}	/* nothing else can be done here */
	errno = saved;
}

static void closed2(){
	if(cfg.fd2)
		fclose(cfg.fd2);
	cfg.fd2 = NULL;
}

int main(int ac, char **av){
	const char *conf_file = DEFAULT_CONFIGURATION_FILE;
	int c;

		/* Default values */
	cfg.debug = false;
	cfg.verbose = false;
	cfg.simulate = false;
	cfg.configtest = false;
	cfg.sublast = false;
	cfg.hostname = NULL;
	cfg.fd2 = NULL;

	mod_Lua = NULL;

	while((c = getopt(ac, av, "hvtdf:SN:2:")) != EOF) switch(c){
#ifdef DEBUG
	case 'd':
		cfg.debug = true;
		puts(MARCEL_COPYRIGHT);
		cfg.verbose = true;
		break;
#endif
	case 'S':
		cfg.simulate = true;
		break;
	case 't':
		cfg.configtest = true;
		/* FALLTHROUGH : -t implies -v */
	case 'v':
		puts(MARCEL_COPYRIGHT);
		cfg.verbose = true;
		break;
	case 'f':
		conf_file = optarg;
		break;
	case 'N':
		cfg.hostname = optarg;
		break;
	case '2':
		cfg.fd2 = fopen(optarg, "w");
		if(!cfg.fd2){
			perror(optarg);
			exit(EXIT_FAILURE);
		}
		atexit(closed2);
		break;
	case 'h':
	default:
		if( c != '?' && c != 'h'){
			fprintf( stderr, "*F* invalid option -- '%c'\n", c);
			c = '?';
		}

		fprintf( c=='?' ? stderr: stdout,
			MARCEL_COPYRIGHT
			"\nA lightweight MQTT publisher\n"
			"\n"
			"Known options are :\n"
			"\t-h : this online help\n"
			"\t-v : enable verbose messages\n"
#ifdef DEBUG
			"\t-d : enable debug messages\n"
#endif
			"\t-S : runs in Simulation mode\n"
			"\t-N<name> : Force the hostname\n"
			"\t-f<directory> : read <directory> for configuration\n"
			"\t\t(default is '%s')\n"
			"\t-t : test configuration file and exit\n"
			"\t-2<file> : Generate D2 documentation file\n",
			conf_file
		);
		exit( c=='?' ? EXIT_FAILURE : EXIT_SUCCESS );
	}

	char hn[256];	/* Arbitrary size (larger is indecent).
					 * As we're in the main() function, this variable will survive
					 * during all this program life.
					 */
	if(!cfg.hostname){
		gethostname(hn, sizeof(hn));	/* HOST_NAME_MAX is not defined everywhere (BSD, MacOS) */
		hn[sizeof(hn)-1] = 0;		/* as gethostname() is not guaranteed to provide \0 string */
		cfg.hostname = hn;
	}

	srand(time(NULL));	/* Initialize random generator */
	init_VarSubstitution( vslookup );
	init_module_core();

	/* ***
	 * Read the configuration
	 * ***
	 * to avoid temporary storage for each file to read,
	 * we chdir() to the configuration directory.
	 * Consequently, files are accessible from the current
	 * directory.
	 *
	 * It's done here to allow postconfInit() to run from
	 * the configuration directory (so Lua's scripts can be load
	 * relatively to this directory)
	 */

		/* keep the cwd */
	char *cwd = realpath(".", NULL);
	if(!cwd){
		perror("current directory");
		exit( EXIT_FAILURE );
	}

#if DEBUG
	if(cfg.debug){
		printf("*d* current directory : %s\n", cwd);
		printf("*d* reading config from : %s\n", conf_file);
	}
#endif

	if(chdir(conf_file)){	/* go to configuration directory */
		perror(conf_file);
		exit( EXIT_FAILURE );
	}


	read_configuration(conf_file, 0);

	if(cfg.fd2){	/* Generate the documentation */
		if(cfg.verbose)
			publishLog('C', "Generating the documentation");

		for(struct Section *s = sections; s; s = s->next){
			if(s->gend2)
				s->gend2(s);
		}
	}

	if(cfg.configtest){
		publishLog('W', "Testing only the configuration ... leaving.");

		if(chdir(cwd)){
			perror(cwd);
			exit( EXIT_FAILURE );
		}
		free(cwd);

		exit(EXIT_SUCCESS);
	}

	puts("");


		/* Init MQTT stuffs */
	conn_opts.reliable = 0;

	if(cfg.Password && !cfg.User){
		publishLog('F', "Password= is set but User= is missing");
		exit(EXIT_FAILURE);
	}
	conn_opts.username = cfg.User;		/* NULL : anonymous connection */
	conn_opts.password = cfg.Password;

	if(cfg.nbrokers > 1){	/* Tried in order, at each (re)connection */
		conn_opts.serverURIs = cfg.Brokers;
		conn_opts.serverURIcount = cfg.nbrokers;
	}

	if(cfg.StatusTopic){	/* Last Will */
		will_opts.topicName = cfg.StatusTopic;
		will_opts.message = STATUS_OFFLINE;
		will_opts.retained = 1;
		will_opts.qos = 1;
		conn_opts.will = &will_opts;
	}

		/* Writing to a closed socket or pipe (i.e. OSCmd= not reading its input)
		 * must return EPIPE instead of killing Marcel.
		 */
	signal(SIGPIPE, SIG_IGN);

		/* Wakes up the main thread on termination signals or broker's connection lost.
		 * Created before connecting as the connection may be lost at any time.
		 */
	if(pipe(sigpipe)){
		perror("pipe()");
		exit(EXIT_FAILURE);
	}
	fcntl(sigpipe[0], F_SETFD, FD_CLOEXEC);	/* not inherited by OSCmd='s commands */
	fcntl(sigpipe[1], F_SETFD, FD_CLOEXEC);

	int err;
	if((err = MQTTClient_create( &cfg.client, cfg.Broker, cfg.ClientID, MQTTCLIENT_PERSISTENCE_NONE, NULL)) != MQTTCLIENT_SUCCESS){
		publishLog('F', "[%s] Failed to create client : %d", cfg.Broker, err);
		exit(EXIT_FAILURE);
	}

	MQTTClient_setCallbacks( cfg.client, NULL, connlost, msgarrived, NULL);

	brokerConnect(true);
	atexit(brkcleaning);

	publishLog('I', MARCEL_COPYRIGHT);

		/* Post conf initialisation to be done after configuration reading */
	if(cfg.verbose)
		publishLog('C', "Initialising modules");

	prepareTopicsFilter();	/* before any subscription */

	for(unsigned int i=0; i<number_of_loaded_modules; ++i){
		if(modules[i]->postconfInit)
			modules[i]->postconfInit(i);
	}

	for(struct Section *s = sections; s; s = s->next){
		if(s->postconfInit)
			s->postconfInit(s);
	}

	if(chdir(cwd)){
		perror(cwd);
		exit( EXIT_FAILURE );
	}
	free(cwd);

		/* Display / publish copyright */
	publishLog('W', "%s v%s starting ...", basename(av[0]), MARCEL_VERSION);

		/* Termination signals handling (see handleTerm()).
		 * Installed here, so the default behaviour (immediate termination)
		 * applies while starting.
		 */
	struct sigaction sa;
	memset(&sa, 0, sizeof(sa));
	sa.sa_handler = handleTerm;
	sigemptyset(&sa.sa_mask);
	sa.sa_flags = SA_RESTART;
	sigaction(SIGINT, &sa, NULL);
	sigaction(SIGTERM, &sa, NULL);

	pthread_attr_t thread_attr;
	if(pthread_attr_init(&thread_attr) || pthread_attr_setdetachstate(&thread_attr, PTHREAD_CREATE_DETACHED)){
		publishLog('F', "Can't initialise threads' attributes");
		exit(EXIT_FAILURE);
	}

	for(struct Section *s = sections; s; s = s->next){
		uint8_t mid = s->id & 0xff;
		uint8_t sid = (s->id >> 8) & 0xff;

		if(mid >= number_of_loaded_modules){
			publishLog('F',"Internal error for [%s] : module ID larger than # loaded modules", s->uid);
			exit( EXIT_FAILURE );
		}

		if(modules[mid]->getSlaveFunction){
			ThreadedFunctionPtr slave = modules[mid]->getSlaveFunction(sid);

			if(slave){
				if(pthread_create( &(s->thread), &thread_attr, slave, s)){	/* returns an error number, not -1 */
					publishLog('F', "[%s] Can't create a processing thread", s->uid);
					exit(EXIT_FAILURE);
				}
			}
#ifdef DEBUG
			else if(cfg.debug)
				publishLog('d', "No threaded slave for [%s]", s->uid);
#endif
		}
	}

		/* Wait for SIGINT or SIGTERM, reconnect if the broker's connection is lost */
	for(;;){
		int wake = waitWakeUp(-1);
		if(wake == WAKE_CONNLOST){
			brokerConnect(false);
			resubscribe();
			publishLog('W', "Broker connection restored");
		} else {
			if(wake >= 0)
				publishLog('W', "Signal %d received : exiting", wake);
			break;
		}
	}
	exit(EXIT_SUCCESS);
}

