FROM golang:1.24-trixie AS build
WORKDIR /src
# GOSUMDB=off: sum.golang.org из сети нестабилен; go.sum в репо отсутствует.
ENV CGO_ENABLED=0 GOFLAGS=-mod=mod GOSUMDB=off
COPY go.mod ./
COPY *.go ./
RUN go build -trimpath -ldflags="-s -w" -o /out/aptly-gw .

FROM debian:trixie
LABEL netrix.stage=docker
LABEL org.opencontainers.image.title="netrix aptly-gw"
LABEL org.opencontainers.image.description="Auth gateway + audit for aptly REST API"

RUN apt-get update && \
    apt-get -y --no-install-recommends install ca-certificates gnupg && \
    apt-get clean && rm -rf /var/lib/apt/lists/*

COPY --from=build /out/aptly-gw /usr/local/bin/aptly-gw

VOLUME ["/data"]

EXPOSE 8081

ENTRYPOINT ["/usr/local/bin/aptly-gw"]
