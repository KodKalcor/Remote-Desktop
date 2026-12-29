FROM alpine:3.23 AS build
RUN apk add --no-cache build-base
WORKDIR /src
COPY include/rd_port.h src/relay_main.c ./
ARG RD_VERSION=1.3.1
RUN cc -std=c23 -O2 -Wall -Wextra -Werror -static -s -DRD_VERSION=\"$RD_VERSION\" relay_main.c -o /rd-relay

FROM scratch
LABEL org.opencontainers.image.vendor="VARNETH INTERACTIVE" org.opencontainers.image.url="https://varneth.ru/"
COPY --from=build /rd-relay /rd-relay
USER 65532:65532
EXPOSE 21118/tcp
ENTRYPOINT ["/rd-relay"]
