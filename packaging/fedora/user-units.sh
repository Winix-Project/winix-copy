#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Manage our maintenance units only; never restart a viewer or native job.
set -eu
test -d /run/systemd/system || exit 0
case "${1:-}" in start|stop) ;; *) exit 2 ;; esac
action=$1
systemctl list-units 'user@*.service' --legend=no --plain --no-pager |
    sed -n -E 's/.*user@([0-9]+)\.service.*/\1/p' |
    while read -r uid; do
        test "$uid" != 0 || continue
        if test "$action" = stop; then
            SYSTEMD_BUS_TIMEOUT=15s systemctl --user -M "$uid@" stop winixcopy-capture.timer winixcopy-capture.service >/dev/null 2>&1 || :
        else
            SYSTEMD_BUS_TIMEOUT=15s systemctl --user -M "$uid@" daemon-reload >/dev/null 2>&1 || :
            if SYSTEMD_BUS_TIMEOUT=15s systemctl --user -M "$uid@" is-enabled --quiet winixcopy-capture.timer; then
                SYSTEMD_BUS_TIMEOUT=15s systemctl --user -M "$uid@" start winixcopy-capture.timer >/dev/null 2>&1 || :
            fi
        fi
    done
