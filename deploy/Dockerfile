# the binary is cross compiled by deploy.sh, so nothing is built on the server
FROM scratch
COPY shmp-server /shmp-server
USER 65534:65534
ENTRYPOINT ["/shmp-server"]
