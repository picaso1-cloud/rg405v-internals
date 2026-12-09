# Clean port test — boot failure and restore

Date: 2026-12-06

## Candidate

- Module: `/home/souhail/Andr36oid/rg405v-kernel/artifacts/rocknix-joypad-clean/rocknix-singleadc-joypad.ko`
  - SHA256 `2006b7fb9608710ebce8bd4faee1484ad9477daff4934091bbb077ef169884fb`
  - Built from local `rg-rotate` 7.1 driver with `iio_read_channel_processed()`; no xtalk/recal/tuning/debug.
- DTB: `/tmp/ums512-rg405v-touch-clean.dtb`
  - SHA256 `9ea56cec69ff86c9bda52aeb39a18d04e5cc4df9652fc00b5b38df65aadfd0ca`
  - Built by removing `amux-channel-mapping` from the working DTS.

## Result

Installed both on the ArchR SD card, rebooted. The device did not reach userspace:

- USB gadget `0525:a4a7` appeared
- no serial console
- no network on `192.168.1.168` or `.130`

This is a boot hang, not a stick-result test.

## Restore

Restored from the `.bak-clean-20261206` backups:

- DTB `5c98b9266956dc64210640f9cfce8480ab2ddfa311b3a555dcdeb22e14655ed8`
- Module `4ea8aa305a6fd057b3712e4e6cd5adc6aa58aebbbd640ea0b3a2f8407923a504`

Card unmounted cleanly after `sync`.

## Next isolation

Do not install both together again.

1. Install only the clean DTB; keep the working `4ea8` module. Test boot.
2. Install only the clean module; keep the old DTB. Test boot.

The clean module uses a different `rg-rotate` init path (`input-polldev`, miyoo/rumble, raw→processed); the DTB change only removes `amux-channel-mapping`. One of them hangs boot.

WiFi/SSH address at the time was `192.168.1.168`; `.130` was stale.
