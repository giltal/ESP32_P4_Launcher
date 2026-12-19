#!/usr/bin/env python3
"""Exercise the actual network-task mode transition with mock radio/NVS calls.

This is not a hardware or concurrency test. Run with a host C compiler:
    python tests/host/espnow_transition_test.py
"""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
src = (root / 'components/lx_net/lx_net.c').read_text()
start = src.index('static esp_err_t resume_driver(void)\n{')
fn = src[start:src.index('static void retry_fire', start)]
# Run the real teardown and idle recovery blocks in the same simulated task.
def block(begin, end):
    pos = src.index(begin)
    return src[pos:src.index(end, pos)]
fn += 'static void release_app(void) { switch (0) { case 0:' + block(
    '               /* the app ended:', 'case CMD_RESTORE:') + '} }\n'
fn += 'static void idle(void) { ' + block(
    'if (s_restart_failed && !s_mode_request', '/* Joined but no address') + '}\n'
stubs = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
typedef int esp_err_t;
#define ESP_OK 0
#define ESP_ERR_INVALID_STATE 1
#define LX_NET_NO_RADIO 4
#define xQueueReset(q) ((void)0)
#define xSemaphoreGive(s) ((void)0)
static bool s_user_only, s_restart_failed, s_saved_want, s_app_mode_used;
static unsigned s_restart_attempts;
#define LX_NET_IDLE 1
#define LX_NET_OFF 2
#define LX_NET_CONNECTING 3
static atomic_bool s_espnow_only;
static atomic_int s_mode_request, s_mode_error;
static bool s_app, s_temp, s_save, s_want, s_started, s_paused, diag_busy;
static int s_retry_timer, s_retries, s_joined_us, s_sta_chan, s_ap_count, s_state;
static char s_ip[16], s_ssid[33], s_pass[65], s_saved_ssid[33], s_saved_pass[65], s_aps[64];
static int stop_count, start_count, join_count, persist_count, retry_count, stop_error, start_error, nvs_error;
static bool persisted;
static bool lx_net_diag_busy(void) { return diag_busy; }
static int esp_timer_stop(int t) { (void)t; retry_count++; return 0; }
static void ap_stop(void) {}
static int esp_wifi_disconnect(void) { assert(s_mode_request); return 0; }
static int esp_wifi_stop(void) { assert(s_mode_request); stop_count++; return stop_error; }
static int wifi_start(void) { start_count++; return start_error; }
static int save_mode(bool b) { persist_count++; if (!nvs_error) persisted=b; return nvs_error; }
static bool file_load(void) { strcpy(s_ssid,"saved"); strcpy(s_pass,"password"); return true; }
static bool radio_start(void) { s_started=true; return true; }
static void join(void) { assert(!s_espnow_only && !s_mode_request); join_count++; }
'''
tests = r'''
int main(void) {
    s_started=true; s_want=true; s_ap_count=8; strcpy(s_ssid,"saved"); strcpy(s_pass,"password");
    s_mode_request=2; apply_mode(false);
    assert(s_espnow_only && persisted && !s_mode_request && !s_mode_error);
    assert(!s_want && s_ap_count==0 && !strcmp(s_pass,"password"));
    assert(stop_count==1 && start_count==1 && retry_count==1 && join_count==0);
    s_mode_request=1; apply_mode(false);
    assert(!s_espnow_only && !persisted && s_want && join_count==1);
    s_app=true; s_mode_request=2; apply_mode(false);
    assert(!s_espnow_only && s_mode_error==ESP_ERR_INVALID_STATE && stop_count==2);
    s_mode_request=6; apply_mode(false); /* explicit app request */
    assert(s_espnow_only && !persisted && persist_count==2 && stop_count==3);
    s_mode_request=5; apply_mode(false);
    assert(!s_espnow_only && !persisted && join_count==2);
    s_app=false; diag_busy=true; s_mode_request=2; apply_mode(false);
    assert(!s_espnow_only && s_mode_error==ESP_ERR_INVALID_STATE);
    diag_busy=false; stop_error=7; s_mode_request=2; apply_mode(false);
    assert(!s_espnow_only && !persisted && s_mode_error==7 && join_count==3);
    stop_error=0; nvs_error=8; s_mode_request=2; apply_mode(false);
    assert(!s_espnow_only && !persisted && s_mode_error==8 && join_count==4);
    nvs_error=0; start_error=9; s_mode_request=2; apply_mode(false);
    assert(!s_espnow_only && s_paused && s_mode_error==9 && join_count==4);
    // Regression: retry OFF then ON after a failed restart must actually join.
    int starts=start_count;
    start_error=0; s_mode_request=2; apply_mode(false);
    assert(s_espnow_only && persisted && s_user_only && !s_paused && start_count==starts+1);
    s_mode_request=1; apply_mode(false);
    assert(!persisted && !s_user_only && !s_mode_error && !s_paused && join_count==5);

    // Setter before any hold, followed by forced exit. The queued setter
    // executes first. Reset at this point would read the unchanged NVS value.
    int writes=persist_count;
    s_app_mode_used=true; s_mode_request=6; apply_mode(false);
    assert(!s_app && s_espnow_only && !persisted && !s_want);
    release_app();
    assert(!s_app_mode_used && !s_espnow_only && join_count==6 && persist_count==writes);

    // A previous app may explicitly restore before it exits. No second restart.
    s_app=true; s_mode_request=6; apply_mode(false);
    s_mode_request=5; apply_mode(false);
    starts=start_count; release_app();
    assert(!s_espnow_only && start_count==starts && persist_count==writes);

    // The opposite policy also survives: Settings OFF, temporary PAPP ON.
    s_mode_request=2; apply_mode(false);
    writes++; assert(persisted && s_user_only && persist_count==writes);
    s_app=true; s_mode_request=5; apply_mode(false);
    assert(!s_espnow_only && persisted && s_want);
    s_temp=true; strcpy(s_saved_ssid,"saved"); strcpy(s_ssid,"temporary");
    int joins=join_count;
    release_app();
    assert(s_espnow_only && !s_want && !s_temp && !strcmp(s_ssid,"saved"));
    assert(persist_count==writes && join_count==joins);

    // Failed auto-restore retains the user's policy. Retry without an extra tap.
    s_mode_request=1; apply_mode(false); writes=persist_count;
    s_app=true; s_mode_request=6; apply_mode(false); joins=join_count;
    start_error=9; release_app();
    assert(!s_espnow_only && !persisted && s_restart_failed && s_state==LX_NET_NO_RADIO);
    idle(); start_error=0; idle();
    assert(!s_paused && !s_restart_failed && join_count==joins+1 && persist_count==writes);
    // A persistent fault must not result in unbounded retries.
    start_error=9; s_mode_request=2; apply_mode(false); starts=start_count;
    for (int i=0;i<8;i++) idle();
    assert(start_count==starts+3 && !persisted && s_paused);
    start_error=0; s_mode_request=2; apply_mode(false);
    assert(!s_paused && persisted && s_espnow_only);

    // Cold start with no radio initialized.
    s_started=false; s_mode_request=5; apply_mode(false);
    release_app(); assert(persisted && s_espnow_only);
    puts("Mock mode transition: PASS");
}
'''
with tempfile.TemporaryDirectory() as d:
    f = Path(d) / 'mode.c'
    f.write_text(stubs + fn + tests)
    exe = Path(d) / 'mode'
    subprocess.run(['cc', '-std=c11', '-Wall', '-Wextra', str(f), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
