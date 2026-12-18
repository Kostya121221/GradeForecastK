FROM ubuntu:24.04 AS base
RUN printf 'Acquire::Retries "3";\n' > /etc/apt/apt.conf.d/80gradeforecast

FROM base AS build
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
    build-essential cmake pkg-config qt6-base-dev libpq-dev libzip-dev libssl-dev \
    libmicrohttpd-dev libcurl4-openssl-dev && rm -rf /var/lib/apt/lists/*
WORKDIR /src
COPY . .
RUN cmake -S . -B /build -DCMAKE_BUILD_TYPE=Release

FROM build AS server-build
RUN cmake --build /build --target gf_rules gf_server --parallel 2 && /build/gf_rules
FROM build AS client-build
RUN cmake --build /build --target gf_client --parallel 2
FROM build AS test-build
RUN cmake --build /build --target gf_test --parallel 2

FROM base AS runtime
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
    libqt6core6t64 libqt6network6t64 libpq5 libzip4t64 libcurl4t64 && rm -rf /var/lib/apt/lists/*
ENV LANG=C.UTF-8
USER 10001:10001

FROM runtime AS server
USER root
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
    libmicrohttpd12t64 curl && rm -rf /var/lib/apt/lists/*
COPY --from=server-build /build/gf_server /usr/local/bin/
USER 10001:10001
ENTRYPOINT ["/usr/local/bin/gf_server"]

FROM runtime AS desktop
USER root
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
    libqt6widgets6t64 qt6-qpa-plugins libxcb-cursor0 fonts-dejavu-core && rm -rf /var/lib/apt/lists/*
USER 10001:10001
WORKDIR /exports

FROM desktop AS test
ENV QT_QPA_PLATFORM=offscreen HOME=/tmp
COPY --from=test-build /build/gf_test /usr/local/bin/
ENTRYPOINT ["/usr/local/bin/gf_test"]

FROM desktop AS client
COPY --from=client-build /build/gf_client /usr/local/bin/
ENTRYPOINT ["/usr/local/bin/gf_client"]
