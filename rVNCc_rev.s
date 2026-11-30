VERSION = 1
REVISION = 2

.macro DATE
.ascii "30.11.2026"
.endm

.macro VERS
.ascii "rVNCc 1.2"
.endm

.macro VSTRING
.ascii "rVNCc 1.2 (30.11.2026)"
.byte 13,10,0
.endm

.macro VERSTAG
.byte 0
.ascii "$VER: rVNCc 1.2 (30.11.2026)"
.byte 0
.endm
