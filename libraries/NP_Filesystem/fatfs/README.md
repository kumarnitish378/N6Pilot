# FatFs R0.16

FAT / exFAT filesystem module by ChaN, <https://elm-chan.org/fsw/ff/>.
Unchanged sources from `ff16.zip`, except `ffconf.h` (N6Pilot's settings,
marked `N6Pilot:`). FatFs is under its own BSD-style license
(LICENSE.txt), which is compatible with the GPL.

The disk I/O layer (`disk_*` functions) is `../NP_Filesystem_diskio.cpp`;
FatFs' sample `diskio.c` and `ffsystem.c` are not used.
