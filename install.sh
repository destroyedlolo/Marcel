#!/usr/bin/env bash

# Target directories

BIN=/usr/local/sbin
LIB=/usr/local/lib/Marcel

# No user changes expected bellow

mkdir -p ${LIB} || { echo "can't create target directory, please check if your user has enough rights" ; exit 1; }

cp *.so ${LIB} || exit 1

cp Marcel ${BIN} || exit 1

echo "please run ldconfig as root"
