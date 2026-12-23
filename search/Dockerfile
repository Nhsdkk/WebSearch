FROM ghcr.io/userver-framework/ubuntu-24.04-userver:v3.2
WORKDIR /app
COPY . .
ARG BUILD_TESTING=ON
RUN cmake -S . -B /app/build -G Ninja -DCMAKE_BUILD_TYPE=Release \
      -DSEARCH_BUILD_WEB=ON -DUSERVER_FEATURE_TESTSUITE=OFF -DBUILD_TESTING=${BUILD_TESTING} \
    && cmake --build /app/build --parallel 4 \
    && /app/build/bin/cli index data/demo.tsv data/demo.bin
ENTRYPOINT ["/bin/sh", "/app/service/docker-entrypoint.sh"]
