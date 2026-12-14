| hook.s - speedorun's view of the dialogs: an INIT that patches the Dialog Manager.
|
| Patches an application installs are the Process Manager's to swap: they act
| only while that application is the current one. These are installed at
| startup, from System Folder:Extensions ("speedorun hook", INIT 128, built by
| scripts/build-speedorun.sh), so they see every application's calls. The INIT
| copies this resource into the system heap, points eight toolbox traps at the
| copy's jump table and answers Gestalt 'SpHk' with the copy's address. Each
| call is written into a ring that speedorun reads: which dialog was created
| (its DLOG number and pointer), which one ModalDialog waits on (the front
| window), which one was closed, which alert was shown. The patches change
| nothing in what the traps do. Position independent: everything is addressed
| from the block's start. Pascal convention: D0-D2/A0-A1 are free.
|
| The layout up to the jump table is HookBlock in speedorun.c; change both.
|
| Copyright (C) 2026  Jonathan Pepin
| SPDX-License-Identifier: GPL-3.0-or-later

	.text
	.globl	hook_start
hook_start:
base:
entry:	bra.w	init			| INIT 31 calls offset 0
magic:	.long	0x5370486B		| 'SpHk'
old:	.fill	8,4,0			| the previous address of each trap, in jump table order
retsave:	.long	0			| GetNewDialog's caller, while the original runs
pending:	.word	0			| its DLOG number, meanwhile
count:	.word	0			| events written so far; entry count % 32 is the next
ring:	.fill	32*12,1,0		| kind.w, id.w, pointer.l, Ticks.l

	.equ	OLD, old-base
	.equ	RETSAVE, retsave-base
	.equ	PENDING, pending-base
	.equ	COUNT, count-base
	.equ	RING, ring-base
	.equ	Ticks, 0x16A
	.equ	WindowList, 0x9D6
	.equ	JUMPS, jumps-base
	.equ	SIZE, hook_end-base

| the jump table: traps A97C, A991, A983, A982, A985, A986, A987, A988
jumps:
	bra.w	getnewdialog
	bra.w	modaldialog
	bra.w	disposedialog
	bra.w	closedialog
	bra.w	alert0
	bra.w	alert1
	bra.w	alert2
	bra.w	alert3

| GetNewDialog(dialogID: INTEGER; dStorage: Ptr; behind: WindowPtr): DialogPtr
| A tail patch, for the pointer: the caller's return is kept in the block while
| the original runs (the Dialog Manager never calls GetNewDialog from inside it).
getnewdialog:
	lea	base(%pc),%a0
	move.w	12(%sp),PENDING(%a0)
	move.l	(%sp)+,RETSAVE(%a0)
	move.l	OLD+0(%a0),%a0
	jsr	(%a0)
	move.w	#'N',%d0
	lea	base(%pc),%a0
	move.w	PENDING(%a0),%d1
	move.l	(%sp),%d2
	bsr	put
	lea	base(%pc),%a0
	move.l	RETSAVE(%a0),-(%sp)
	rts

| ModalDialog(filterProc: ModalFilterProcPtr; VAR itemHit: INTEGER): waits on the front window
| Written once per window: Standard File calls it hundreds of times a second
modaldialog:
	move.l	WindowList.w,%d2
	lea	base(%pc),%a0
	move.w	COUNT(%a0),%d1
	subq.w	#1,%d1
	and.w	#31,%d1
	mulu.w	#12,%d1
	lea	RING(%a0,%d1.w),%a1
	cmp.w	#'M',(%a1)
	bne.s	1f
	cmp.l	4(%a1),%d2
	beq.s	2f
1:	move.w	#'M',%d0
	moveq	#0,%d1
	bsr	put
2:	moveq	#1,%d0
	bra	chain

| DisposeDialog(theDialog: DialogPtr), CloseDialog(theDialog: DialogPtr)
disposedialog:
	moveq	#2,%d0
	bra	closing
closedialog:
	moveq	#3,%d0
closing:
	move.w	%d0,-(%sp)
	move.w	#'D',%d0
	moveq	#0,%d1
	move.l	6(%sp),%d2
	bsr	put
	move.w	(%sp)+,%d0
	bra	chain

| Alert, StopAlert, NoteAlert, CautionAlert(alertID: INTEGER; filterProc: ModalFilterProcPtr): INTEGER
alert0:	moveq	#4,%d0
	bra	alerting
alert1:	moveq	#5,%d0
	bra	alerting
alert2:	moveq	#6,%d0
	bra	alerting
alert3:	moveq	#7,%d0
alerting:
	move.w	%d0,-(%sp)
	move.w	#'A',%d0
	move.w	10(%sp),%d1
	moveq	#0,%d2
	bsr	put
	move.w	(%sp)+,%d0

| on to the previous address of trap D0.w (its index in the jump table)
chain:
	lea	base(%pc),%a0
	add.w	%d0,%d0
	add.w	%d0,%d0
	move.l	OLD(%a0,%d0.w),-(%sp)
	rts

| put: one event, D0.w kind, D1.w id, D2.l pointer; uses A0-A1 and D1
put:
	lea	base(%pc),%a0
	move.w	%d1,-(%sp)
	moveq	#31,%d1
	and.w	COUNT(%a0),%d1
	mulu.w	#12,%d1
	lea	RING(%a0,%d1.w),%a1
	move.w	%d0,(%a1)+
	move.w	(%sp)+,(%a1)+
	move.l	%d2,(%a1)+
	move.l	Ticks.w,(%a1)
	addq.w	#1,COUNT(%a0)
	rts

| Gestalt 'SpHk': pascal OSErr (OSType selector, long *response), the block's address
gestalt:
	movea.l	4(%sp),%a0
	lea	base(%pc),%a1
	move.l	%a1,(%a0)
	clr.w	12(%sp)
	movea.l	(%sp)+,%a0
	addq.l	#8,%sp
	jmp	(%a0)

traps:	.word	0xA97C, 0xA991, 0xA983, 0xA982, 0xA985, 0xA986, 0xA987, 0xA988

| The INIT, run once from the resource at startup
init:
	movem.l	%d0-%d7/%a0-%a6,-(%sp)
	move.l	#SIZE,%d0
	.short	0xA51E			| _NewPtrSys: A0
	move.l	%a0,%d0
	beq.s	1f
	movea.l	%a0,%a2
	movea.l	%a0,%a1
	lea	base(%pc),%a0
	move.l	#SIZE,%d0
	.short	0xA02E			| _BlockMove (flushes the caches)
	lea	traps(%pc),%a3
	moveq	#0,%d4
0:	move.w	(%a3)+,%d0
	.short	0xA746			| _GetToolTrapAddress: D0 trap, A0 address
	move.l	%a0,OLD(%a2,%d4.w)
	move.w	-2(%a3),%d0
	movea.l	%a2,%a0
	adda.w	#JUMPS,%a0
	adda.w	%d4,%a0
	.short	0xA647			| _SetToolTrapAddress: A0 address, D0 trap
	addq.w	#4,%d4
	cmp.w	#32,%d4
	blt.s	0b
	move.l	#0x5370486B,%d0
	movea.l	%a2,%a0
	adda.w	#gestalt-base,%a0
	.short	0xA3AD			| _NewGestalt: D0 selector, A0 function
1:	movem.l	(%sp)+,%d0-%d7/%a0-%a6
	rts

	.globl	hook_end
hook_end:
