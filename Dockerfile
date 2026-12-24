FROM ubuntu:24.04 AS build
RUN apt-get update && apt-get install -y --no-install-recommends \
    cmake g++ libboost-dev libnghttp2-dev libssl-dev make \
    && rm -rf /var/lib/apt/lists/*
WORKDIR /src
COPY CMakeLists.txt ./
COPY src/ src/
RUN cmake -S . -B /out -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF \
    && cmake --build /out --parallel 2

FROM ubuntu:24.04
COPY --from=build /out/vash /usr/local/bin/vash
USER 65532:65532
EXPOSE 8080 8443
ENTRYPOINT ["/usr/local/bin/vash", "--bind", "0.0.0.0"]
CMD ["--port", "8080"]
