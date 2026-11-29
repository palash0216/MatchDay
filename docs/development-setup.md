# Development Setup

## Requirements
- Windows 11 with WSL2 and Ubuntu 24.04 (or native Linux)
- GCC 13+, CMake 3.21+, Ninja, vcpkg, VS Code with the WSL extension

## 1. Install tools (Ubuntu)
```bash
sudo apt update && sudo apt upgrade -y
sudo apt install -y build-essential cmake ninja-build git curl zip unzip tar \
  pkg-config autoconf automake libtool bison flex python3 gh
```

## 2. Install vcpkg
```bash
git clone https://github.com/microsoft/vcpkg.git ~/vcpkg
~/vcpkg/bootstrap-vcpkg.sh -disableMetrics
echo 'export VCPKG_ROOT="$HOME/vcpkg"' >> ~/.bashrc
echo 'export PATH="$VCPKG_ROOT:$PATH"' >> ~/.bashrc
source ~/.bashrc
```

## 3. GitHub access and clone
```bash
gh auth login && gh auth setup-git
mkdir -p ~/projects && cd ~/projects
gh repo clone <user>/matchday
```
Keep the repo inside the Linux file system (`~/projects`), not under `/mnt/c` — builds are much slower there.

## 4. Build and run the backend
```bash
cd backend
cmake --preset debug
cmake --build --preset debug
./build/debug/matchday
```

## Troubleshooting
- **"Waiting for cache lock" during apt:** the automatic updater is running. If it hangs,
  run `wsl --shutdown` in PowerShell, then `sudo dpkg --configure -a` in Ubuntu.
  Optional: `sudo systemctl disable unattended-upgrades`.
- **`code .` fails with "Exec format error":** WSL interop was unregistered (systemd bug). Fix:
  ```bash
  sudo sh -c 'echo :WSLInterop:M::MZ::/init:PF > /usr/lib/binfmt.d/WSLInterop.conf'
  sudo systemctl restart systemd-binfmt
  ```
  then `wsl --shutdown` in PowerShell.