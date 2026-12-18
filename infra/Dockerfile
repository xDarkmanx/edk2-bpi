FROM debian:trixie

LABEL netrix.stage=docker
LABEL org.opencontainers.image.title="netrix aptly"
LABEL org.opencontainers.image.description="Aptly Debian repository manager (REST API)"

ENV DEBIAN_FRONTEND=noninteractive
# GPG-ключи для подписи публикаций живут в томе данных, а не в слое контейнера.
ENV GNUPGHOME=/var/lib/aptly/gnupg

RUN apt-get update && \
    apt-get -y --no-install-recommends install \
        aptly ca-certificates gnupg curl && \
    apt-get clean && rm -rf /var/lib/apt/lists/*

COPY aptly.conf /root/.aptly.conf

VOLUME ["/var/lib/aptly"]

EXPOSE 8080

# Entrypoint 'aptly' allows ad-hoc CLI via:
#   docker compose run --rm aptly repo list
# Config picked up from default ~/.aptly.conf for both CMD and ad-hoc CLI.
ENTRYPOINT ["aptly"]
CMD ["api", "serve", "-listen=0.0.0.0:8080"]
