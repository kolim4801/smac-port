#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
SELF_DIR=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd -P)
exec /bin/sh "$SELF_DIR/install/smacport-install.sh" "$@"
