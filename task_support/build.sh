#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
mkdir -p bin
cp Makefile.unix src/Makefile.var
make -C src -j2 ../bin/3proxy CC=cc LN=cc 'CFLAGS=-O1 -g -c -pthread -fno-strict-aliasing -D_THREAD_SAFE -D_REENTRANT -DWITH_POLL -DNOPLUGINS -DNOCRYPT' 'LDFLAGS=-pthread' WOLFSSL_CHECK=false OPENSSL_CHECK=false PCRE_CHECK=false PAM_CHECK=false
