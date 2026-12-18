#!/usr/bin/env bash
# this script is used to
# - enable / disable the build of particular modules
# - create/update Makefiles

# ==================
# Configuration Area
# ==================
# Uncomment lines of stuffs to be enabled

# Lua callbacks and plugs-in
BUILD_LUA=1

if [ ${BUILD_LUA+x} ]; then
	# Repetitive task
	BUILD_EVERY=1
fi

# UPS / NUT server
BUILD_UPS=1

# Write to flat files
BUILD_OUTFILE=1

# Write to flat files
BUILD_ONOFF=1

# Dead Publisher Dectector
BUILD_DPD=1

# SHT31 local probe
BUILD_SHT31=1

# AXP20X local probe
BUILD_AXP20X=1

# 1 wire probes handling
BUILD_1WIRE=1

# Alerting
BUILD_ALERT=1

# File system notification
BUILD_INOTIFY=1

# Meteo forcast using OpenWeatherMap
BUILD_METEOOWM=1

# TaHoma's local API
BUILD_TAHOMA=1

# Freebox v4/v5 figures
# Historic : not tested anymore
# BUILD_FREEBOXV5=1

# RFXcom handling
BUILD_RFXTRX=1

# Hoymiles' inverters figures (from the DTU's MQTT data)
BUILD_HOYMILES=1

# Example plugin
# This one is strictly NO-USE. Its only purpose is to demonstrate how to build a plugin
# BUILD_DUMMY=1

### 
# Development related
###

# Enable debugging messages
# DEBUG=1

# MCHECK - check memory concistency (see glibc's mcheck())
# MCHECK=1

# Where to generate ".so" plugins
# ---
# production's target directory
# PLUGIN_DIR=/usr/local/lib/Marcel
# During development, being clean and keep everything in our own directory
PLUGIN_DIR=$( pwd )

# -------------------------------------
#      END OF CONFIGURATION AREA
# DON'T MODIFY ANYTHING AFTER THIS LINE
# DON'T MODIFY ANYTHING AFTER THIS LINE
# DON'T MODIFY ANYTHING AFTER THIS LINE
# DON'T MODIFY ANYTHING AFTER THIS LINE
# -------------------------------------

# Error is fatal
set -e

# =============================
# Configure external components
# =============================

echo -e "\nSet build options\n=================\n"

# Target OS : some modules rely on Linux only interfaces
OS=$( uname -s )
echo "Target system : $OS"

if [ "$OS" != "Linux" ]; then
	if [ ${BUILD_SHT31+x} ]; then
		echo "*W* mod_sht31 disabled : it needs Linux's i2c-dev interface"
		unset BUILD_SHT31
	fi
	if [ ${BUILD_AXP20X+x} ]; then
		echo "*W* mod_axp20x disabled : it needs Linux's i2c-dev interface"
		unset BUILD_AXP20X
	fi
	if [ ${BUILD_INOTIFY+x} ]; then
		echo "*W* mod_inotify disabled : it needs Linux's inotify"
		unset BUILD_INOTIFY
	fi
	if [ ${MCHECK+x} ]; then
		echo "*W* MCHECK disabled : mcheck() and mallinfo2() are GNU libc only"
		unset MCHECK
	fi
fi

# eventfd() is Linux's but also available on recent FreeBSD and NetBSD
if [ ${BUILD_DPD+x} ] && ! echo '#include <sys/eventfd.h>' | ${CC:-cc} -E -x c - > /dev/null 2>&1; then
	echo "*W* mod_dpd disabled : eventfd() not available on this system"
	unset BUILD_DPD
fi

# dlopen() is part of the libc on BSD : libdl may not exist
if echo 'int main(void){ return 0; }' | ${CC:-cc} -x c - -ldl -o /dev/null > /dev/null 2>&1; then
	LIBDL="-ldl"
else
	LIBDL=""
	echo "No libdl : dlopen() is expected to be in the libc"
fi

CFLAGS="-Wall -O2 -fPIC -Wextra -Wformat=2 -Wshadow"
RDIR=$( pwd )

if [ ${BUILD_LUA+x} ]; then
# Hardcode test Lua version
# Development purpose only or if pkg-config doesn't work
#
#	LUA_DIR=/home/laurent/Projets/lua-5.3.4/install
#	LUA="-isystem $LUA_DIR/include"
#	LUALIB="-L$LUA_DIR/lib"
#
# If used, uncomment the lines above and comment out system's Lua
# detection bellow.

# Find out system's installed Lua

	VERLUA=$( lua -v 2>&1 | grep -o -E '[0-9]\.[0-9]' )
	echo -n "Lua's version :" $VERLUA

	# pkg-config's name depends on the system : lua5.4 (Debian), lua-5.4 (FreeBSD), lua54 ...
	LUAPC=""
	for pc in lua$VERLUA lua-$VERLUA lua${VERLUA/./}; do
		if [ -n "$VERLUA" ] && pkg-config --exists $pc > /dev/null 2>&1; then
			LUAPC=$pc
			break
		fi
	done

	if [ -n "$LUAPC" ]; then
		echo "  (Packaged as $LUAPC)"
		LUA="\$(shell pkg-config --cflags $LUAPC ) -DLUA"
		LUALIB="\$(shell pkg-config --libs $LUAPC )"
	elif pkg-config --cflags lua > /dev/null 2>&1; then
		echo " (unpackaged)"
		LUA="\$(shell pkg-config --cflags lua ) -DLUA"
		LUALIB="\$(shell pkg-config --libs lua )"
	else
		echo " - No package found"
		echo "Workaround : edit this remake file to hardcode where Lua is installed."
		echo
		exit 1
	fi

else
	echo "Lua not used"
fi

# Enable JSon-c for modules having to handle Json data as well as curl
if [[ -n "${BUILD_METEOOWM+x}" || -n "${BUILD_TAHOMA+x}" || -n "${BUILD_ALERT+x}" || -n "${BUILD_HOYMILES+x}" ]]; then
	JSON="\$(shell pkg-config --cflags json-c ) -DUSE_CURL"
	JSONLIB="\$(shell pkg-config --libs json-c ) -lcurl"
else
	echo 'No need for Curl and json'
fi

if [ ${DEBUG+x} ]; then
	echo "Debuging code enabled"
	DEBUG="-DDEBUG"
else
	echo "DEBUG not defined"
fi

if [ ${MCHECK+x} ]; then
	echo "Memory checking activated"

	MCHECK='-DMCHECK="mcheck(NULL)"'
	MCHECK_LIB="-lmcheck"
else
	echo "No memory checking"
fi


# =================
# Rebuild Makefiles
# =================

echo -e "\nBuild Makefiles\n===============\n"

echo "# global Makefile that is calling sub directories ones" > Makefile
echo >> Makefile
echo "gotoall: all" >> Makefile
echo >> Makefile

echo "# Clean previous builds sequels" >> Makefile
echo "clean:" >> Makefile
echo -e "\trm -f *.so Marcel" >> Makefile
echo -e "\trm -f Modules/*/*.o" >> Makefile

echo >> Makefile
echo "# Build everything" >> Makefile
echo "all:" >> Makefile
if [ ${BUILD_LUA+x} ]; then
	echo -e '\t$(MAKE) -C Modules/mod_Lua' >> Makefile
fi
if [ ${BUILD_EVERY+x} ]; then
	echo -e '\t$(MAKE) -C Modules/mod_every' >> Makefile
fi
if [ ${BUILD_UPS+x} ]; then
	echo -e '\t$(MAKE) -C Modules/mod_ups' >> Makefile
fi
if [ ${BUILD_OUTFILE+x} ]; then
	echo -e '\t$(MAKE) -C Modules/mod_outfile' >> Makefile
fi
if [ ${BUILD_ONOFF+x} ]; then
	echo -e '\t$(MAKE) -C Modules/mod_OnOff' >> Makefile
fi
if [ ${BUILD_DPD+x} ]; then
	echo -e '\t$(MAKE) -C Modules/mod_dpd' >> Makefile
fi
if [ ${BUILD_SHT31+x} ]; then
	echo -e '\t$(MAKE) -C Modules/mod_sht31' >> Makefile
fi
if [ ${BUILD_AXP20X+x} ]; then
	echo -e '\t$(MAKE) -C Modules/mod_axp20x' >> Makefile
fi
if [ ${BUILD_1WIRE+x} ]; then
	echo -e '\t$(MAKE) -C Modules/mod_1wire' >> Makefile
fi
if [ ${BUILD_ALERT+x} ]; then
	echo -e '\t$(MAKE) -C Modules/mod_alert' >> Makefile
fi
if [ ${BUILD_INOTIFY+x} ]; then
	echo -e '\t$(MAKE) -C Modules/mod_inotify' >> Makefile
fi
if [ ${BUILD_METEOOWM+x} ]; then
	echo -e '\t$(MAKE) -C Modules/mod_OpenWeatherMap' >> Makefile
fi
if [ ${BUILD_FREEBOXV5+x} ]; then
	echo -e '\t$(MAKE) -C Modules/mod_freeboxV5' >> Makefile
fi
if [ ${BUILD_FREEBOXOS+x} ]; then
	echo -e '\t$(MAKE) -C Modules/mod_freeboxOS' >> Makefile
fi
if [ ${BUILD_RFXTRX+x} ]; then
	echo -e '\t$(MAKE) -C Modules/mod_RFXtrx' >> Makefile
fi
if [ ${BUILD_TAHOMA+x} ]; then
	echo -e '\t$(MAKE) -C Modules/mod_TaHoma' >> Makefile
fi
if [ ${BUILD_HOYMILES+x} ]; then
	echo -e '\t$(MAKE) -C Modules/mod_Hoymiles' >> Makefile
fi
if [ ${BUILD_DUMMY+x} ]; then
	echo -e '\t$(MAKE) -C Modules/mod_dummy' >> Makefile
fi
echo -e '\t$(MAKE) -C Modules/Marcel' >> Makefile

# =============================
# Rebuild modules' own Makefile
# =============================

if [ ${BUILD_LUA+x} ]; then
	cd Modules/mod_Lua
	LFMakeMaker -v +f=Makefile --opts="$CFLAGS $LUA $DEBUG $MCHECK $LUALIB" *.c -so=../../mod_Lua.so > Makefile
	cd ../..
fi

if [ ${BUILD_EVERY+x} ]; then
	cd Modules/mod_every
	LFMakeMaker -v +f=Makefile --opts="$CFLAGS $LUA $DEBUG $MCHECK" *.c -so=../../mod_every.so > Makefile
	cd ../..
fi

if [ ${BUILD_UPS+x} ]; then
	cd Modules/mod_ups
	LFMakeMaker -v +f=Makefile --opts="$CFLAGS $LUA $DEBUG $MCHECK" *.c -so=../../mod_ups.so > Makefile
	cd ../..
fi

if [ ${BUILD_OUTFILE+x} ]; then
	cd Modules/mod_outfile
	LFMakeMaker -v +f=Makefile --opts="$CFLAGS $LUA $DEBUG $MCHECK" *.c -so=../../mod_outfile.so > Makefile
	cd ../..
fi

if [ ${BUILD_ONOFF+x} ]; then
	cd Modules/mod_OnOff
	LFMakeMaker -v +f=Makefile --opts="$CFLAGS $LUA $DEBUG $MCHECK" *.c -so=../../mod_OnOff.so > Makefile
	cd ../..
fi

if [ ${BUILD_DPD+x} ]; then
	cd Modules/mod_dpd
	LFMakeMaker -v +f=Makefile --opts="$CFLAGS $LUA $DEBUG $MCHECK" *.c -so=../../mod_dpd.so > Makefile
	cd ../..
fi

if [ ${BUILD_SHT31+x} ]; then
	cd Modules/mod_sht31
	LFMakeMaker -v +f=Makefile --opts="$CFLAGS $LUA $DEBUG $MCHECK" *.c -so=../../mod_sht31.so > Makefile
	cd ../..
fi

if [ ${BUILD_AXP20X+x} ]; then
	cd Modules/mod_axp20x
	LFMakeMaker -v +f=Makefile --opts="$CFLAGS $LUA $DEBUG $MCHECK" *.c -so=../../mod_axp20x.so > Makefile
	cd ../..
fi

if [ ${BUILD_1WIRE+x} ]; then
	cd Modules/mod_1wire
	LFMakeMaker -v +f=Makefile --opts="$CFLAGS $LUA $DEBUG $MCHECK" *.c -so=../../mod_1wire.so > Makefile
	cd ../..
fi

if [ ${BUILD_ALERT+x} ]; then
	cd Modules/mod_alert
	LFMakeMaker -v +f=Makefile --opts="$CFLAGS $LUA $DEBUG $MCHECK" *.c -so=../../mod_alert.so > Makefile
	cd ../..
fi
if [ ${BUILD_INOTIFY+x} ]; then
	cd Modules/mod_inotify
	LFMakeMaker -v +f=Makefile --opts="$CFLAGS $LUA $DEBUG $MCHECK" *.c -so=../../mod_inotify.so > Makefile
	cd ../..
fi

if [ ${BUILD_METEOOWM+x} ]; then
	cd Modules/mod_OpenWeatherMap
	LFMakeMaker -v +f=Makefile --opts="$CFLAGS $LUA $JSON $DEBUG $MCHECK" *.c -so=../../mod_owm.so > Makefile
	cd ../..
fi

if [ ${BUILD_FREEBOXV5+x} ]; then
	cd Modules/mod_freeboxV5
	LFMakeMaker -v +f=Makefile --opts="$CFLAGS $LUA $DEBUG $MCHECK" *.c -so=../../mod_freeboxV5.so > Makefile
	cd ../..
fi

if [ ${BUILD_FREEBOXOS+x} ]; then
	cd Modules/mod_freeboxOS
	LFMakeMaker -v +f=Makefile --opts="$CFLAGS $LUA $DEBUG $MCHECK" *.c -so=../../mod_freeboxOS.so > Makefile
	cd ../..
fi

if [ ${BUILD_RFXTRX+x} ]; then
	cd Modules/mod_RFXtrx
	LFMakeMaker -v +f=Makefile --opts="$CFLAGS $LUA $DEBUG $MCHECK" *.c -so=../../mod_RFXtrx.so > Makefile
	cd ../..
fi

if [ ${BUILD_TAHOMA+x} ]; then
	cd Modules/mod_TaHoma
	LFMakeMaker -v +f=Makefile --opts="$CFLAGS $LUA $JSON $DEBUG $MCHECK" *.c -so=../../mod_TaHoma.so > Makefile
	cd ../..
fi

if [ ${BUILD_HOYMILES+x} ]; then
	cd Modules/mod_Hoymiles
	LFMakeMaker -v +f=Makefile --opts="$CFLAGS $LUA $JSON $DEBUG $MCHECK" *.c -so=../../mod_Hoymiles.so > Makefile
	cd ../..
fi

if [ ${BUILD_DUMMY+x} ]; then
	cd Modules/mod_dummy
	LFMakeMaker -v +f=Makefile --opts="$CFLAGS $LUA $DEBUG $MCHECK" *.c -so=../../mod_dummy.so > Makefile
	cd ../..
fi

# ==============================
# Rebuild Marcel's core Makefile
# ==============================

cd Modules/Marcel

LFMakeMaker -v +f=Makefile --opts="$CFLAGS $DEBUG $MCHECK $JSON $LUALIB $JSONLIB \
	-DPLUGIN_DIR='\"$PLUGIN_DIR\"' -L$PLUGIN_DIR \
	-L$RDIR -lpaho-mqtt3c -lm $LIBDL -Wl,--export-dynamic -lpthread \
	" *.c -t=../../Marcel > Makefile

#echo
#echo "Don't forget if you want to run it without installing first"
#echo export LD_LIBRARY_PATH=$PLUGIN_DIR:$LD_LIBRARY_PATH

echo
echo "Makefiles are created"
if [ "$OS" != "Linux" ]; then
	echo "Makefiles are using GNU make's syntax : build with 'gmake'"
fi
