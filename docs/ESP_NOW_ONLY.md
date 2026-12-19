# Wi-Fi on/off and ESP-NOW (experimental)

In Settings → Wi-Fi and time, toggle **Wi-Fi: on/off** without restarting the board.
Off disables Wi-Fi networking (scans, STA joins/reconnects and SoftAP) but leaves
saved credentials and Ethernet unchanged. ESP-NOW can still use the radio.
Turning Wi-Fi back on resumes normal operation and reconnects to the saved network.
A transition waits for a blocking scan, if any, before changing the setting.

With Wi-Fi off, an ESPN app can request an allowed channel via `start(channel)`.
An explicit channel mismatch returns `PAPP_E_IO`; channel 0 still means the
current channel. The setting does not remove interference from other networks.
The C6 firmware must support ESPN; firmware from other vendors may behave differently.

## PAPP control

- `papp_wifi_is_enabled()`: returns 1 when Wi-Fi networking is enabled, 0 when
  disabled, or a negative `PAPP_E_*` value. An enabled network policy does not
  imply that the board is associated with an access point.
- `papp_wifi_set_enabled(bool enabled)` overrides the effective policy for the
  current PAPP run. Stop an active ESPN session before changing it. The setter
  returns `PAPP_E_OK` or a negative error. During a transition the getter can
  return `PAPP_E_LIMIT`. Never treat a negative result as a boolean.

Only Settings writes the preference to NVS. For example, Gate can call
`papp_wifi_set_enabled(false)` before starting ESPN on a fixed channel.
The Launcher stops ESPN and restores the user's preference during normal or
forced teardown, even if the app never acquired NET. A reboot loads the
Settings preference directly. Existing apps may still restore explicitly.
An app can temporarily turn networking on too, so ask the user before
enabling Wi-Fi when their preference is off.

A timeout can leave a request in the network queue. Teardown queues restoration
behind it. If the driver cannot restart, the preference still applies and the
network task retries on up to three idle timeouts. Scan or a subsequent mode
change can retry again. Association and DHCP can finish after the setter returns.

The new helpers use the existing optional ESPN v2 `get_only`/`set_only` slots
with inverse polarity. The existing `papp_espn_get_only()` and
`papp_espn_set_only()` names remain supported, and the ESPN import minimum stays
at v1. Previously compiled PAPPs need no rebuild. On earlier firmware without
the necessary slots, the new helpers return `PAPP_E_UNSUPPORTED`. This policy
is not a security boundary and does not change file access.

## Test plan (requires a device)
- Start with Settings on and then off. Run a PAPP overriding each preference
  and test normal exit, forced exit, and reset. Repeat without starting ESPN.
  Verify the original preference and the saved network after each run.
- Check the red off and green on colours after touch and keyboard focus.
- Save a working network; turn Wi-Fi off while connected and during a scan,
  confirm no P4 reboot; then power cycle, open Wi-Fi
  settings: no scan, association, retry or DHCP; saved credentials intact.
- Use USB DevLink and ESPN app; test start(1), start(6), start(8), start(11),
  and compare ESPN info().channel with the requested channel; check packet
  transfers, repeats, RSSI and latency. Confirm channel mismatch is an error.
- Test scan requests (UI/NET/diagnostic), NET join, SoftAP, failed radio start,
  pause/resume, app exit and relaunch. Check for unwanted channel excursions
  with Wi-Fi capture or a second radio.
- Turn Wi-Fi back on and verify the saved network reconnects without reboot.
- From a PAPP, toggle Wi-Fi using the SDK helpers, before and after a stopped
  ESPN session. Confirm legacy PAPP binaries still run and older firmware
  reports PAPP_E_UNSUPPORTED for the new helpers.
- Confirm normal mode is the default and existing Wi-Fi/app behavior unchanged.

Tested (PR #159): Guition 7" v3.2 in this mode, start(6) -> channel 6, ping/pong with a 7" v1.0
on channel 11 (50/50); off + restart rejoins the saved network. Not tried: another board in this mode on
other channels, app NET scan/join/SoftAP refusals.
