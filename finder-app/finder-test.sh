#!/bin/sh
# Tester script for assignment 1, 2, 3 and 4
# Works both on host (files in repo) and on Buildroot target
# (executables in PATH, config in /etc/finder-app/conf)

set -e
set -u

NUMFILES=10
WRITESTR=AELD_IS_FUN
WRITEDIR=/tmp/aeld-data

# Config location: Buildroot target uses /etc/finder-app/conf, host uses conf/
if [ -f /etc/finder-app/conf/username.txt ]; then
    CONFDIR=/etc/finder-app/conf
elif [ -f ../conf/username.txt ]; then
    CONFDIR=../conf
elif [ -f conf/username.txt ]; then
    CONFDIR=conf
else
    CONFDIR=/etc/finder-app/conf
fi
username=$(cat "$CONFDIR/username.txt")

if [ $# -lt 3 ]; then
    echo "Using default value ${WRITESTR} for string to write"
    if [ $# -lt 1 ]; then
        echo "Using default value ${NUMFILES} for number of files to write"
    else
        NUMFILES=$1
    fi
else
    NUMFILES=$1
    WRITESTR=$2
    WRITEDIR=/tmp/aeld-data/$3
fi

MATCHSTR="The number of files are ${NUMFILES} and the number of matching lines are ${NUMFILES}"

echo "Writing ${NUMFILES} files containing string ${WRITESTR} to ${WRITEDIR}"
rm -rf "${WRITEDIR}"

# assignment.txt: /etc/finder-app/conf on target, ../conf on host
if [ -f /etc/finder-app/conf/assignment.txt ]; then
    assignment=$(cat /etc/finder-app/conf/assignment.txt)
elif [ -f ../conf/assignment.txt ]; then
    assignment=$(cat ../conf/assignment.txt)
else
    assignment="assignment4"
fi

if [ "$assignment" != 'assignment1' ]; then
    mkdir -p "$WRITEDIR"
    if [ -d "$WRITEDIR" ]; then
        echo "$WRITEDIR created"
    else
        exit 1
    fi
fi

# Use writer/finder.sh from PATH (Buildroot installs them in /usr/bin)
for i in $( seq 1 $NUMFILES ); do
    writer "$WRITEDIR/${username}$i.txt" "$WRITESTR"
done

OUTPUTSTRING=$(finder.sh "$WRITEDIR" "$WRITESTR")
echo "$OUTPUTSTRING" > /tmp/assignment4-result.txt

rm -rf /tmp/aeld-data

set +e
echo "${OUTPUTSTRING}" | grep "${MATCHSTR}"
if [ $? -eq 0 ]; then
    echo "success"
    exit 0
else
    echo "failed: expected  ${MATCHSTR} in ${OUTPUTSTRING} but instead found ${OUTPUTSTRING}"
    exit 1
fi
