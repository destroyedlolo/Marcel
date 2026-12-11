/* Weather forecast using OpenWeatherMap
 * Process daily request
 *  
 * This file is part of Marcel project and is following the same
 * license rules (see LICENSE file)
 *
 * 03/11/2022 - LF - Move to V8
 */

#include "mod_owm.h"
#include "../Marcel/MQTT_tools.h"
#include "../Marcel/Version.h"
#include "../Marcel/CURL_helpers.h"

#include <curl/curl.h>
#include <json-c/json.h>

#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <assert.h>

static short int doy=-1;	/* Day of the year ... do we switched to another day ? */

static const char URLMETEOD[] = "http://api.openweathermap.org/data/2.5/forecast/daily?q=%s&mode=json&units=%s&lang=%s&appid=%s";
static const char URLMETEOCUR[] = "http://api.openweathermap.org/data/2.5/weather?q=%s&mode=json&units=%s&lang=%s&appid=%s";

		/* Note : URLMETEOD _has_ to be longer than URLMETEOCUR */

static void MeteoD(struct section_OWMQuery *ctx){
	CURL *curl;
	enum json_tokener_error jerr = json_tokener_success;

	publishLog('T', "Querying Meteo Daily '%s'", ctx->section.uid);

	if((curl = curl_easy_init())){
		char url[strlen(URLMETEOD) + strlen(ctx->city) + strlen(ctx->units) + strlen(ctx->lang) + strlen(mod_owm.apikey)];	/* Thanks to %s, Some room left for \0 */

		CURLcode res;
		struct MemoryStruct chunk;

		chunk.memory = malloc(1);
		chunk.size = 0;

		sprintf(url, URLMETEOD, ctx->city, ctx->units, ctx->lang, mod_owm.apikey);
		curl_easy_setopt(curl, CURLOPT_URL, url);
		curl_easy_setopt(curl, CURLOPT_USERAGENT, "Marcel/" MARCEL_VERSION);
		curl_easy_setopt(curl, CURLOPT_TIMEOUT, (long)sectionTimeout(&ctx->section, OWM_TIMEOUT));	/* Never block forever */

		curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, WriteMemoryCallback);
		curl_easy_setopt(curl, CURLOPT_WRITEDATA, (void *)&chunk);
		curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1);	/* Multi-threaded : no signal for timeouts */

		bool inerror = false;	/* ok, seems we succeeded */
		if((res = curl_easy_perform(curl)) == CURLE_OPERATION_TIMEDOUT)
			SectionTimeout(&ctx->section, true, "OpenWeatherMap not responding (timeout after %ds)", sectionTimeout(&ctx->section, OWM_TIMEOUT));
		else if(res == CURLE_OK)
			SectionTimeoutOver(&ctx->section);	/* It answered */

		if(res == CURLE_OK){	/* Processing data */
			json_object * jobj = json_tokener_parse_verbose(chunk.memory, &jerr);
			if(jerr != json_tokener_success){
				publishLog('E', "[%s] Querying meteo daily: %s", ctx->section.uid, json_tokener_error_desc(jerr));
			} else {
				struct json_object *wlist;

				if( json_object_object_get_ex( jobj, "list", &wlist) ){
					int nbre = json_object_array_length(wlist);
					char l[MAXLINE];
					for(int i=0; i<nbre; i++){
						struct json_object *wo = json_object_array_get_idx( wlist, i );	/* Weather's object */
						struct json_object *wod;
						if( json_object_object_get_ex( wo, "dt", &wod) ){	/* Weather's data */
							int lm = snprintf(l, MAXLINE, "%s/%d/time", ctx->section.topic, i) + 2;
							owmPublish(&ctx->section, l, lm, "%u", json_object_get_int(wod));
						} else {
							publishLog('E', "[%s] Querying meteo : no dt", ctx->section.uid);
							inerror = true;
						}

						if( json_object_object_get_ex( wo, "temp", &wod ) ){
							struct json_object *swod;
							if( json_object_object_get_ex( wod, "day", &swod) ){
								int lm = snprintf(l, MAXLINE, "%s/%d/temperature/day", ctx->section.topic, i) + 2;
								owmPublish(&ctx->section, l, lm, "%.2lf", json_object_get_double(swod));
							} else {
								publishLog('E', "[%s] Querying meteo : no temp/day", ctx->section.uid);
								inerror = true;
							}

							if( json_object_object_get_ex( wod, "night", &swod) ){
								int lm = snprintf(l, MAXLINE, "%s/%d/temperature/night", ctx->section.topic, i) + 2;
								owmPublish(&ctx->section, l, lm, "%.2lf", json_object_get_double(swod));
							} else {
								publishLog('E', "[%s] Querying meteo : no temp/night", ctx->section.uid);
								inerror = true;
							}

							if( json_object_object_get_ex( wod, "eve", &swod) ){
								int lm = snprintf(l, MAXLINE, "%s/%d/temperature/evening", ctx->section.topic, i) + 2;
								owmPublish(&ctx->section, l, lm, "%.2lf", json_object_get_double(swod));
							} else {
								publishLog('E', "[%s] Querying meteo : no temp/eve", ctx->section.uid);
								inerror = true;
							}

							if( json_object_object_get_ex( wod, "morn", &swod) ){
								int lm = snprintf(l, MAXLINE, "%s/%d/temperature/morning", ctx->section.topic, i) + 2;
								owmPublish(&ctx->section, l, lm, "%.2lf", json_object_get_double(swod));
							} else {
								publishLog('E', "[%s] Querying meteo : no temp/morn", ctx->section.uid);
								inerror = true;
							}
						} else {
							publishLog('E', "[%s] Querying meteo : no temp", ctx->section.uid);
							inerror = true;
						}

						if( json_object_object_get_ex( wo, "weather", &wod) ){
							wod = json_object_array_get_idx( wod, 0 );
							struct json_object *swod;
							if( json_object_object_get_ex( wod, "description", &swod) ){
								int lm = snprintf(l, MAXLINE, "%s/%d/weather/description", ctx->section.topic, i) + 2;
								const char *ts = json_object_get_string(swod);
								if(!ts)
									ts = "";
								owmPublish(&ctx->section, l, lm, "%s", ts);	/* Data from the network */
							} else {
								publishLog('E', "[%s] Querying meteo : no weather/description", ctx->section.uid);
								inerror = true;
							}

							if( json_object_object_get_ex( wod, "icon", &swod) ){
								int lm = snprintf(l, MAXLINE, "%s/%d/weather/code", ctx->section.topic, i) + 2;
								const char *ts = json_object_get_string(swod);
								if(!ts)
									ts = "";
								owmPublish(&ctx->section, l, lm, "%s", ts);	/* Data from the network */
								int dayornight = (strlen(ts) > 2 && ts[2] == 'd');	/* i.e. "01d" */

									/* Accurate weathear icon */
								if( json_object_object_get_ex( wod, "id", &swod) ){
									lm = snprintf(l, MAXLINE, "%s/%d/weather/acode", ctx->section.topic, i) + 2;	/* reuse the one of weather/code */
									owmPublish(&ctx->section, l, lm, "%d", convWCode(json_object_get_int(swod), dayornight));
								} else {
									publishLog('E', "[%s] Querying meteo : no weather/id", ctx->section.uid);
									inerror = true;
								}
							} else {
								publishLog('E', "[%s] Querying meteo : no weather/icon", ctx->section.uid);
								inerror = true;
							}
						} else {
							publishLog('E', "[%s] Querying meteo : no weather", ctx->section.uid);
							inerror = true;
						}


						if( json_object_object_get_ex( wo, "pressure", &wod) ){
							int lm = snprintf(l, MAXLINE, "%s/%d/pressure", ctx->section.topic, i) + 2;
							owmPublish(&ctx->section, l, lm, "%.2lf", json_object_get_double(wod));
						} else {
							publishLog('E', "[%s] Querying meteo : no pressure", ctx->section.uid);
							inerror = true;
						}

						if( json_object_object_get_ex( wo, "clouds", &wod) ){
							int lm = snprintf(l, MAXLINE, "%s/%d/clouds", ctx->section.topic, i) + 2;
							owmPublish(&ctx->section, l, lm, "%d", json_object_get_int(wod));
						} else {
							publishLog('E', "[%s] Querying meteo : no clouds", ctx->section.uid);
							inerror = true;
						}

						if( json_object_object_get_ex( wo, "snow", &wod) ){
							int lm = snprintf(l, MAXLINE, "%s/%d/snow", ctx->section.topic, i) + 2;
							owmPublish(&ctx->section, l, lm, "%d", json_object_get_int(wod));
						} else {
							int lm = snprintf(l, MAXLINE, "%s/%d/snow", ctx->section.topic, i) + 2;
							owmPublish(&ctx->section, l, lm, "0");	/* No snow */
						}

						if( json_object_object_get_ex( wo, "speed", &wod) ){
							int lm = snprintf(l, MAXLINE, "%s/%d/wind/speed", ctx->section.topic, i) + 2;
							owmPublish(&ctx->section, l, lm, "%.2lf", json_object_get_double(wod));
						} else {
							publishLog('E', "[%s] Querying meteo : no speed", ctx->section.uid);
							inerror = true;
						}

						if( json_object_object_get_ex( wo, "deg", &wod) ){
							int lm = snprintf(l, MAXLINE, "%s/%d/wind/direction", ctx->section.topic, i) + 2;
							owmPublish(&ctx->section, l, lm, "%d", json_object_get_int(wod));
						} else {
							publishLog('E', "[%s] Querying meteo : no deg", ctx->section.uid);
							inerror = true;
						}
					}
				} else {
					publishLog('E', "[%s] Querying meteo : no list", ctx->section.uid);
					inerror = true;
				}
			}
			json_object_put(jobj);
		} else {
			publishLog('E', "[%s] Querying meteo : %s", ctx->section.uid, curl_easy_strerror(res));
			inerror = true;
		}

			/* Check if we switched to another day */
		time_t now;
		struct tm tmt;
		time(&now);
		localtime_r(&now, &tmt);
		if(doy != tmt.tm_yday){
			doy = tmt.tm_yday;

			publishLog('T', "[%s] Querying current meteo", ctx->section.uid);

			free(chunk.memory);
			chunk.memory = malloc(1);
			chunk.size = 0;
			
			sprintf(url, URLMETEOCUR, ctx->city, ctx->units, ctx->lang, mod_owm.apikey);
			curl_easy_setopt(curl, CURLOPT_URL, url);

			if((res = curl_easy_perform(curl)) == CURLE_OPERATION_TIMEDOUT)
				SectionTimeout(&ctx->section, true, "OpenWeatherMap not responding (timeout after %ds)", sectionTimeout(&ctx->section, OWM_TIMEOUT));
			else if(res == CURLE_OK)
				SectionTimeoutOver(&ctx->section);	/* It answered */

			if(res == CURLE_OK){	/* Processing data */
				json_object * jobj = json_tokener_parse_verbose(chunk.memory, &jerr);
				if(jerr != json_tokener_success){
					publishLog('E', "[%s] Querying current meteo : %s", ctx->section.uid, json_tokener_error_desc(jerr));
					inerror = true;
				} else {
					struct json_object *wsys;
					if( json_object_object_get_ex(jobj, "sys", &wsys) ){
						char l[MAXLINE];

						struct json_object *wdt;
						if( json_object_object_get_ex(wsys, "sunrise", &wdt ) ){
							now = json_object_get_int(wdt);

							int lm = snprintf(l, MAXLINE, "%s/sunrise", ctx->section.topic) + 2;
							localtime_r(&now, &tmt);
							owmPublish(&ctx->section, l, lm, "%02u:%02u", tmt.tm_hour, tmt.tm_min);
						
							lm = snprintf(l, MAXLINE, "%s/sunrise/GMT", ctx->section.topic) + 2;
							gmtime_r(&now, &tmt);
							owmPublish(&ctx->section, l, lm, "%02u:%02u", tmt.tm_hour, tmt.tm_min);
							publishLog('T', "[%s] sunrise published", ctx->section.uid);
						} else {
							publishLog('E', "[%s] Querying meteo : no sunrise", ctx->section.uid);
							inerror = true;
						}
						
						if( json_object_object_get_ex(wsys, "sunset", &wdt ) ){
							now = json_object_get_int(wdt);

							int lm = snprintf(l, MAXLINE, "%s/sunset", ctx->section.topic) + 2;
							localtime_r(&now, &tmt);
							owmPublish(&ctx->section, l, lm, "%02u:%02u", tmt.tm_hour, tmt.tm_min);
						
							lm = snprintf(l, MAXLINE, "%s/sunset/GMT", ctx->section.topic) + 2;
							gmtime_r(&now, &tmt);
							owmPublish(&ctx->section, l, lm, "%02u:%02u", tmt.tm_hour, tmt.tm_min);
							publishLog('T', "[%s] sunset published", ctx->section.uid);
						} else {
							publishLog('E', "[%s] Querying meteo : no sunset", ctx->section.uid);
							inerror = true;
						}
					} else {
						publishLog('E', "[%s] Querying meteo : Bad response from server (no sys object)", ctx->section.uid);
						inerror = true;
					}
				}
				publishLog('T', "[%s] current meteo published", ctx->section.uid);
				json_object_put(jobj);
			} else {
				publishLog('E', "[%s] Querying meteo : %s", ctx->section.uid, curl_easy_strerror(res));
				inerror = true;
			}
		}

		SectionError((struct Section *)ctx, inerror);

			/* Cleanup */
		curl_easy_cleanup(curl);
		free(chunk.memory);
	}
}

void *processWFDaily(void *actx){
	struct section_OWMQuery *s = (struct section_OWMQuery *)actx;

		/* Sanity checks */
	if(!s->section.topic){
		publishLog('F', "[%s] Topic must be set. Dying ...", s->section.uid);
		SectionError((struct Section *)s, true);
		pthread_exit(0);
	}

	if(s->section.sample < 600){
		publishLog('E', "[%s] Sample time can't be less than 600. Dying ...", s->section.uid);
		SectionError((struct Section *)s, true);
		pthread_exit(0);
	}

	if(!s->city){
		publishLog('E', "[%s] City not specified. Dying ...", s->section.uid);
		SectionError((struct Section *)s, true);
		pthread_exit(0);
	}

	publishLog('I', "Launching a processing flow for Meteo Daily '%s'", s->section.uid);

	for(bool first=true;; first=false){	/* Infinite publishing loop */
		if(isDisabled((struct Section *)s)){
#ifdef DEBUG
			if(cfg.debug)
				publishLog('d', "[%s] is disabled", s->section.uid);
#endif
		} else if( !first || s->section.immediate )
			MeteoD(s);

		waitNextTick(&s->section.nextTick, s->section.sample);
	}
}
