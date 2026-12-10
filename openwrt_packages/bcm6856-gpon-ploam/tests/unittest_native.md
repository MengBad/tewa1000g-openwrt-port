# M3 PLOAM/OMCI native unit-test transcript (tracked copy)

> Equivalent copy of `unittest_native.log`. The `.log` extension is matched by `.gitignore:4 (*.log)` and is silently untracked; this `.md` is the version-controlled evidence artifact.

```text
=== TEWA-1000G M3 PLOAM/OMCI native unit-test evidence ===
Timestamp: 2026-12-10T16:03:23.3349741+08:00
Host: 废物台式机 / Windows Microsoft Windows NT 10.0.26300.0
Compiler: MSVC cl.exe 19.44.35207 (VS 2022 BuildTools 14.44.35207), x64
Build: cl /nologo /W3 /D_CRT_SECURE_NO_WARNINGS /FI<msvc_shim.h> /I../src test_gpon.c + gpon_util.c gpon_ploam.c gpon_cfg.c gpon_sm.c gpon_omci.c
Note: msvc_shim.h is a build-only no-op #define __attribute__(x) shim (no source files modified).
Run command: .\test_gpon.exe  (working dir: tests/)
=== PROGRAM OUTPUT ===
gpon-ploam unit tests
  GPON_TX_COMPILED_IN = 0 (must be 0)
  tx auth file        = /etc/gpon/tx_authorized
  sn under test       = TCLG1A2B3C4D

  [expected-failure] fixture illegal_ranging_in_o2: line 10: state is O2-Standby, expected O4-Ranging

----------------------------------------
RESULT: 166 passed, 0 failed, 166 total
STATUS: PASS
=== END PROGRAM OUTPUT ===
Process exit code: 0

=== PER-TEST BREAKDOWN (instrumented driver, same test_gpon.c TU) ===
Build: per_test_driver.c #includes test_gpon.c with main renamed; calls each of the 23 TEST() functions in main() order, reading the same static g_pass/g_fail counters.
per-test breakdown (assertions executed via CHECK macro)
No. TEST_NAME PASS_ASSERT FAIL_ASSERT STATUS
 1  test_ploam_crc_and_parse                           9   0  PASS
 2  test_o1_to_o2_requires_edge_and_psync              8   0  PASS
 3  test_o1_to_o2_requires_psync_lock                  2   0  PASS
 4  test_full_ladder_o1_to_o5                         17   0  PASS
 5  test_eqd_computation                               4   0  PASS
 6  test_illegal_transitions_rejected                 10   0  PASS
 7  test_assign_onu_id_serial_mismatch                 4   0  PASS
 8  test_lof_drop_and_deactivate                       4   0  PASS
 9  test_omci_parse_build_roundtrip                    9   0  PASS
10  test_omci_tcont                                    8   0  PASS
11  test_omci_gem_port                                 7   0  PASS
12  test_omci_vlan_tagging_filter                      5   0  PASS
13  test_omci_mac_bridge_port_config                   4   0  PASS
14  test_omci_mib_upload                               7   0  PASS
15  test_omci_get_all_alarms                           3   0  PASS
16  test_omci_not_implemented_is_loud                  9   0  PASS
17  test_omci_only_accepted_in_o5                      2   0  PASS
18  test_cfg_defaults_are_rx_only                      3   0  PASS
19  test_cfg_parse_uci                                 8   0  PASS
20  test_cfg_unknown_mode_falls_back_to_rx_only        5   0  PASS
21  test_rx_only_lock_is_airtight                     20   0  PASS
22  test_debugfs_text_parsers                          9   0  PASS
  [expected-failure] fixture illegal_ranging_in_o2: line 10: state is O2-Standby, expected O4-Ranging
23  test_replay_fixtures                               9   0  PASS
TOTAL: 23 tests, 166 assertions passed, 0 failed, 166 total
Per-test driver exit code: 0
```
