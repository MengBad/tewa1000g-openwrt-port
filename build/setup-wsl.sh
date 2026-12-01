#!/bin/bash
# WSL 环境准备脚本
set -e
echo "=== 安装编译环境 ==="
sudo apt update
sudo apt install -y \
  build-essential git bison flex \
  libssl-dev device-tree-compiler swig \
  python3 python3-dev python3-setuptools \
  gcc-aarch64-linux-gnu binutils-aarch64-linux-gnu \
  libgnutls28-dev uuid-dev bc \
  libpython3-dev

echo "=== 验证 ==="
aarch64-linux-gnu-gcc --version | head -1
make --version | head -1
bison --version | head -1
flex --version
