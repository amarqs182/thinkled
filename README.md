# ThinkLED

Native Omarchy app, CLI, and `systemd --user` daemon to configure ThinkPad hardware LEDs:

- **Fingerprint / Power ring** (`tpacpi::power`)
- **Lid logo "i" dot** (`tpacpi::lid_logo_dot`)

Configure default (idle) behavior and priority-ordered **event rules** with animation, intensity, speed, and color — including real-time `fprintd` / `elan-fprintd` biometric prompts (blinking when waiting for your finger, flashing on match/fail, pulsing during enroll), battery/AC states, lockscreen, microphone mute, and desktop notifications.

## Keyboard Shortcuts

| Key | Action |
| --- | --- |
| `1` / `2` | Switch between Fingerprint / Power and Lid logo LED |
| `Tab` | Switch between Default state and Events |
| `Space` | Test selected LED on hardware |
| `Ctrl+S` | Save configuration and apply to daemon |
| `Ctrl+R` | Refresh hardware and daemon status |
| `?` | Show or hide keyboard shortcuts |
| `Q` | Quit |

## CLI Usage

```bash
thinkled status [--json]
thinkled set power --animation pulse --intensity 80 --speed 600
thinkled event power fingerprint_needed --enable --animation blink_fast --color "#00E676"
thinkled event lid fingerprint_needed --enable --animation blink_fast
thinkled test lid --animation heartbeat --duration 3000
thinkled trigger fingerprint_needed --duration 4000
```

## Non-root Hardware Access (udev) & Daemon

Install the udev rule once so the user daemon can write to `/sys/class/leds/tpacpi::*` without root:

```bash
thinkled udev-rules | sudo tee /etc/udev/rules.d/99-thinkled.rules
sudo udevadm control --reload-rules
sudo udevadm trigger -s leds
```

Enable the background daemon:

```bash
mkdir -p ~/.config/systemd/user
thinkled systemd-unit > ~/.config/systemd/user/thinkled.service
systemctl --user daemon-reload
systemctl --user enable --now thinkled.service
```

## Build & Test

```bash
./bin/build
./bin/test -V
cmake --install build --prefix ~/.local
```
