# Ubuntu with what the checks need: Blood, a compiler it can use, and the programs that clipboard and trash call.
FROM ubuntu:24.04
RUN apt-get update && apt-get install -y --no-install-recommends \
        ca-certificates clang curl git libclang-rt-18-dev lld llvm python3 ripgrep && rm -rf /var/lib/apt/lists/*
COPY install-blood /usr/local/bin/
RUN install-blood /opt/blood
ENV PATH=/opt/blood:$PATH
RUN useradd --create-home worker
USER worker
WORKDIR /home/worker
