VERSION = 1
REVISION = 3

.macro DATE
.ascii "20.12.2026"
.endm

.macro VERS
.ascii "rVNCc 1.3"
.endm

.macro VSTRING
.ascii "rVNCc 1.3 (20.12.2026)"
.byte 13,10,0
.endm

.macro VERSTAG
.byte 0
.ascii "$VER: rVNCc 1.3 (20.12.2026)"
.byte 0
.endm
