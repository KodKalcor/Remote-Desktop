FROM alpine:3.23 AS build
RUN apk add --no-cache build-base
WORKDIR /src
COPY include/rd_port.h src/relay_main.c ./
RUN cc -std=c11 -O2 -Wall -Wextra -Werror -static -s relay_main.c -o /rd-relay

FROM scratch
COPY --from=build /rd-relay /rd-relay
USER 65532:65532
EXPOSE 21118/tcp
ENTRYPOINT ["/rd-relay"]
