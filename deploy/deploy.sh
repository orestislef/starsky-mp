#!/usr/bin/env bash
# builds the relay for linux and (re)starts it on the server. run from git bash.
# remove it all again with: deploy/deploy.sh remove
set -euo pipefail
cd "$(dirname "$0")"
[ -f server.env ] || { echo "copy server.env.example to server.env and fill it in" >&2; exit 1; }
. ./server.env
HOST="$SHMP_SSH_HOST"
KEY="$SHMP_SSH_KEY"
DIR=/opt/starsky-mp

if [ "${1:-}" = remove ]; then
    ssh -i "$KEY" "$HOST" "cd $DIR && docker compose down --rmi all && rm -r $DIR"
    exit
fi

JOIN_KEY="$(tr -d '\r\n' < ../join.key)" # created by build.bat, also compiled into the mod
[ ${#JOIN_KEY} -eq 32 ] || { echo "join.key is not 32 characters" >&2; exit 1; }

mkdir -p ../build
(cd ../server && CGO_ENABLED=0 GOOS=linux GOARCH=amd64 go build -trimpath -ldflags='-s -w' -o ../build/shmp-server .)
ssh -i "$KEY" "$HOST" "mkdir -p $DIR && umask 077 && cat > $DIR/.env" <<< "SHMP_JOIN_KEY=$JOIN_KEY"
scp -q -i "$KEY" Dockerfile docker-compose.yml ../build/shmp-server "$HOST:$DIR/"
ssh -i "$KEY" "$HOST" "cd $DIR && chmod 755 shmp-server && docker compose up -d --build && docker compose ps"
