#!/bin/sh
# Sign every program in $PREFIX, pack it all into a self-extracting archive,
# sign that, too, and write it to standard output. The Dockerfile's `signed`
# and `trial` run this at `docker run` time, for a release.
#
# aas-sign takes AZURE_CLIENT_ID and AZURE_TENANT_ID from the environment,
# and gets its access token from Azure with GitHub's OIDC, for which it needs
# ACTIONS_ID_TOKEN_REQUEST_URL and ACTIONS_ID_TOKEN_REQUEST_TOKEN. It tries
# again by itself when the network fails.
set -e
: "${AAS_SIGN_ENDPOINT:?not set}"
: "${AAS_SIGN_ACCOUNT:?not set}"
: "${AAS_SIGN_PROFILE:?not set}"

# Standard output is for the archive alone
exec 3>&1 1>&2

sign() {
    aas-sign sign --endpoint "$AAS_SIGN_ENDPOINT" \
                  --account  "$AAS_SIGN_ACCOUNT" \
                  --profile  "$AAS_SIGN_PROFILE" "$@"
}

find "$PREFIX" -type f \( -name '*.exe' -o -name '*.dll' \) >/list
sign --files-from /list
7z a -mx=9 -mtm=- /wasmdevkit.7z "$PREFIX"
cat /7z/7z.sfx /wasmdevkit.7z >/wasmdevkit.7z.exe
sign /wasmdevkit.7z.exe

cat /wasmdevkit.7z.exe >&3
