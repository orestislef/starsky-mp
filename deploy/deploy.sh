#!/usr/bin/env bash
# builds the relay for linux and (re)starts it on the server. run from git bash.
# show the logs players sent: deploy/deploy.sh logs
# remove it all again, logs too: deploy/deploy.sh remove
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

if [ "${1:-}" = logs ]; then
    # newest last, the 10 latest. control characters are stripped, players write these files.
    ssh -i "$KEY" "$HOST" "cd $DIR/logs && ls | tail -10 | while read -r f; do echo \"== \$f\"; tr -cd '\11\12\40-\176' < \"\$f\"; done"
    exit
fi

JOIN_KEY="$(tr -d '\r\n' < ../join.key)" # created by build.bat, also compiled into the mod
[ ${#JOIN_KEY} -eq 32 ] || { echo "join.key is not 32 characters" >&2; exit 1; }

mkdir -p ../build
(cd ../server && CGO_ENABLED=0 GOOS=linux GOARCH=amd64 go build -trimpath -ldflags='-s -w' -o ../build/shmp-server .)
ssh -i "$KEY" "$HOST" "mkdir -p $DIR/logs && chown 65534:65534 $DIR/logs && umask 077 && cat > $DIR/.env" <<< "SHMP_JOIN_KEY=$JOIN_KEY"
scp -q -i "$KEY" Dockerfile docker-compose.yml ../build/shmp-server "$HOST:$DIR/"
ssh -i "$KEY" "$HOST" "cd $DIR && chmod 755 shmp-server && docker compose up -d --build && docker compose ps"
