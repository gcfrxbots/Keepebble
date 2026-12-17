FROM python:3.13-slim-bookworm

RUN apt-get update && apt-get install -y --no-install-recommends \
    build-essential \
    curl \
    git \
    nodejs \
    npm \
    libsdl2-2.0-0 \
    libglib2.0-0 \
    libpixman-1-0 \
    libsndio7.0 \
    zlib1g \
    xvfb \
    ca-certificates \
    && rm -rf /var/lib/apt/lists/*

RUN curl -LsSf https://astral.sh/uv/install.sh | sh
ENV PATH="/root/.local/bin:${PATH}"

RUN uv tool install pebble-tool --python 3.13 && pebble sdk install latest

RUN apt-get update && apt-get install -y --no-install-recommends \
    x11vnc \
    novnc \
    websockify \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /app
CMD ["pebble", "build"]
