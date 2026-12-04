#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# ssh options for the head unit, shared by the nbt-*.sh scripts. $1: host key alias (one pinned key per address).
echo "-o HostKeyAlgorithms=+ssh-dss -o PubkeyAcceptedAlgorithms=+ssh-dss -o MACs=+hmac-sha1 \
-o StrictHostKeyChecking=accept-new -o UserKnownHostsFile=/state/known_hosts -o HostKeyAlias=$1 \
-o ServerAliveInterval=15"
