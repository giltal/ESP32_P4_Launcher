#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Compile actual production install and disk-return routing against a deterministic fake USB host."""
from pathlib import Path
base=Path(__file__).resolve().parents[2]
msc=(base/'components/usb_host_msc/src/msc_host.c').read_text()
disk=(base/'components/lx_usbdisk/lx_usbdisk.c').read_text()
hcd=(base/'components/usb/hcd_dwc.c').read_text()
assert 'pipe_t *pipe = calloc(1, sizeof(pipe_t));' in hcd
assert 'usb_dwc_hal_chan_set_pid(pipe->chan_obj, pipe->saved_pid);' in hcd

def extract(s,start,end):
 a=s.index(start);b=s.index(end,a);return s[a:b]
# Transfer request macros, unmodified mass-reset, new helper and complete real install entrypoints.
prefix=extract(msc,'#define USB_MASS_REQ_INIT_RESET','#define USB_MASS_REQ_INIT_GET_MAX_LUN')
prefix+=extract(msc,'#define FEATURE_SELECTOR_ENDPOINT','\n\n',)
# Macro above includes the complete endpoint setup initializer.
functions=extract(msc,'static esp_err_t msc_mass_reset(', '\n/**')
functions+=extract(msc,'#if CONFIG_IDF_TARGET_ESP32P4\nstatic esp_err_t msc_sync_returned_optical(', 'esp_err_t msc_host_uninstall_device(')
# Route through actual initial selection and install call in take_device; mock filesystem mounting.
first=extract(disk,'static bool take_device(', '    msc_host_device_info_t info;')
first=first.replace('    usb_disk_t *u = &s_disks[index];','    (void)index;')
first+='    msc_deinit_device(dev, false);\n    return true;\n}\n'
queue=extract(disk,'static void next_waiting(', '/* An optical or floppy')
connected=extract(disk,'        case EV_CONNECTED:', '        case EV_DISCONNECTED:')
returned=extract(disk,'        case EV_RETURN:', '\n        }\n    }\n}')
route='static void event(ev_t ev) { switch (ev.type) {\n'+connected+returned+'\n} }\n'
# Source-level invariant: return is reached only after app cleanup; production body is unchanged.
svc=(base/'components/lx_loader/lx_svc_usbh.c').read_text()
assert 'if (cleanup_complete) lx_usbdisk_return_lent();' in svc
assert 'if (free_dev(&s_devs[i]))' in svc
(base/'build/optical-reclaim-production.inc').write_text(prefix+'\n'+functions+'\n'+first+'\n'+queue+'\n'+route)
