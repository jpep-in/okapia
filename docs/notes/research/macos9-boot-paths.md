# Mac OS boot paths: real Macs, SheepShaver, the probe, Blue and DingusPPC

> Diagrams, 2026-12-01, for [Mac OS 9.1 to 9.2.2](macos9-nanokernel2.md); Blue and DingusPPC added 2026-12-02. Seven ways
> a Mac OS reaches its NanoKernel and the Finder: a real New World Mac, Blue, the probe's New World route, SheepShaver as
> Okapia runs it today, the probe's Old World route, DingusPPC, a real Old World Mac. Colours: Apple's code as shipped
> (grey), SheepShaver and Okapia (blue), the probe's additions (orange), the other emulators' own code (purple), how far
> each path gets (green, red where it stops).

## Side by side, layer by layer

One column per path, one row per layer, from the ROM down to the Finder. A box that spans several columns is a layer
those paths share. Blue sits next to the New World Mac it imitates from above (its own kernel and tree), DingusPPC next
to the Old World Mac it imitates from below (Apple's firmware on emulated chips); the probes and SheepShaver are between.
DingusPPC's column is its Beige G3, where it reaches the Finder; its Blue and White G3 runs Apple's real Open Firmware 3
and Trampoline and stops early (last row).

```mermaid
block-beta
    columns 8
    h0["Layer"] h1["Real New World<br/>iMac, B&W G3, G4"] h2["Blue<br/>its own kernel, a JIT"] h3["Probe, New World<br/>9.1 usable"] h4["SheepShaver today<br/>Okapia's engine"] h5["Probe, Old World<br/>cold start, begun"] h6["DingusPPC<br/>Beige G3, low level"] h7["Real Old World<br/>9500, Beige G3"]
    l1["ROM"] r1["1 MB boot ROM<br/>+ Mac OS ROM file"] r2["Mac OS ROM file<br/>from the startup disk"] r3["Mac OS ROM file 6.1<br/>from the 9.1 CD"] r4["9500 ROM, 4 MB<br/>patched by PatchROM"]:2 r6["the Beige's 4 MB ROM,<br/>unpatched"] r7["4 MB ROM<br/>on the motherboard"]
    l2["Firmware"] f1["Open Firmware 3"] f2["none: Blue writes<br/>the boot info itself"] f3["fake Open Firmware<br/>client interface, run once"] f4["none"]:2 f6["Apple's HWInit and<br/>Open Firmware 2, emulated"] f7["HWInit +<br/>Open Firmware 1.0.5 / 2.x"]
    l3["Device tree"] t1["OF's tree, flattened<br/>by the Trampoline"] t2["its own iMac tree,<br/>built in C"] t3["the Trampoline's tree,<br/>grafted: a B&W G3"] t4["SheepShaver's nodes<br/>video, ethernet"]:2 t6["OF's tree"] t7["OF's tree"]
    l4["Kernel records<br/>ConfigInfo..."] c1["written by<br/>the Trampoline"] c2["written by Blue,<br/>no Trampoline"] c3["the Trampoline's,<br/>rebuilt for identity"] c4["ConfigInfo,<br/>patched"] c5["ConfigInfo in the ROM,<br/>complete"]:3
    l5["NanoKernel"] k1["2 from the ROM file<br/>2.21 in 6.1, 2.27 in 8.8"] k2["its own version 2,<br/>native code"] k3["2.21 from 6.1,<br/>Apple's, run as is"] k4["1, patched"] k5["2.21 from krnl 0,<br/>cold start"] k6["1, then 2 from krnl 0<br/>swapped in by boot 3"]:2
    l6["MMU"] m1["real MMU"] m2["none for the guest"] m3["none: logical = physical<br/>kpx"]:3 m6["emulated MMU"] m7["real MMU"]
    l12["Processor"] p1["PowerPC 750 / G4"] p2["JIT to the host,<br/>about 1.2 G instr/s"] p3["kpx interpreter,<br/>or the jit-ppc JIT"] p4["kpx interpreter"]:2 p6["interpreter"] p7["PowerPC 604 / 750"]
    l7["Interrupts"] i1["board handler"] i2["Blue's own,<br/>in its kernel"] i3["Apple's Heathrow handler<br/>+ register model"] i4["SheepShaver's glue<br/>into NanoKernel 1"] i5["Apple's TNT handler<br/>+ Grand Central glue"] i6["Apple's handler on<br/>emulated chips"] i7["board handler"]
    l8["68k emulator<br/>and toolbox start"] e1["Apple's"] e2["Apple's, JIT-compiled"] e3["Apple's, SheepShaver's patched copy<br/>+ EMUL_OPs"]:3 e6["Apple's"]:2
    l9["Devices"] d1["chips, parcels,<br/>card drivers"] d2["modelled chips: Burgundy,<br/>DBDMA, Cuda, VIA, USB;<br/>its own disk and display ndrvs"] d3["EMUL_OPs + parcels,<br/>a Burgundy + DBDMA model,<br/>boot nodes for StartLib"] d4["EMUL_OPs: disk, video,<br/>ADB, sound, network"]:2 d6["emulated chips: ATA,<br/>Screamer, DBDMA, Cuda,<br/>ATI card with its ROM"] d7["chips, ROM and<br/>card drivers"]
    l10["System, boot 3"] b1["boot 3"]:3 b4["boot 3, krnl swap<br/>turned into no-ops"]:2 b6["boot 3 loads krnl 0<br/>from 8.6"]:2
    l11["Furthest"] z1["Finder,<br/>8.1 to 9.2.2"] z2["Finder 9.1 in 2.2 s<br/>headless; 9.2.2 with a<br/>modified ROM file"] z3["Finder 9.1: input, sound,<br/>shared folder; 20 s from<br/>the CD, 9 s with JIT + fast start"] z4["Finder 7.5.2 to 9.0.4<br/>9.1 stops in boot 3"] z5["SysError 12<br/>trap AA6B"] z6["Finder 9.1 and 9.2.2;<br/>B&W G3: SysError 10<br/>at Ticks 107, no USB"] z7["Finder: 9.1 on a 9500,<br/>9.2.2 on a Beige G3"]
    classDef head fill:#4a4a4a,stroke:#333,color:#fff
    classDef layer fill:#f4f4f4,stroke:#999,color:#111
    classDef apple fill:#e0e0e0,stroke:#555,color:#111
    classDef sheep fill:#cfe3f7,stroke:#2b6cb0,color:#111
    classDef probe fill:#fbd9a8,stroke:#c46a00,color:#111
    classDef other fill:#e2d4f0,stroke:#6b3fa0,color:#111
    classDef ok fill:#cdebc5,stroke:#2f7d32,color:#111
    classDef stop fill:#f8c9c4,stroke:#c0392b,color:#111
    class h0,h1,h2,h3,h4,h5,h6,h7 head
    class l1,l2,l3,l4,l5,l6,l12,l7,l8,l9,l10,l11 layer
    class r1,r2,r3,r6,r7,f1,f6,f7,t1,t6,t7,c1,c5,k1,k3,k5,k6,m1,m7,p1,p7,i1,i6,i7,e1,e2,e6,d1,d7,b1,b6 apple
    class r4,f4,t4,c4,k4,m3,p3,p4,i4,e3,d4,b4 sheep
    class f3,t3,c3,i3,i5,d3 probe
    class f2,t2,c2,k2,m2,p2,i2,d2,m6,p6,d6 other
    class z1,z2,z3,z4,z6,z7 ok
    class z5 stop
```

## The pieces

- **Open Firmware**: the PowerPC Macs' boot firmware (IEEE 1275). It probes PCI and builds the device tree. On Old
  World PCI Macs it lives in the motherboard ROM next to Mac OS; on New World Macs it is the whole boot ROM.
- **The Trampoline**: on New World Macs, the program inside the "Mac OS ROM" file that reads Open Firmware's tree,
  prepares the parcels (libraries and drivers chosen by node), writes the kernel's records, then leaves Open Firmware.
- **ConfigInfo** and the other records: what the NanoKernel is told at entry: where the images are, the page map,
  segments, BATs, which interrupt handler to use.
- **NanoKernel**: the PowerPC kernel under Mac OS. Version 1 (Power Macs up to 8.5) runs one task; version 2 (from 8.6)
  adds Multiprocessing Services with Mac OS as the "blue task". 9.1's MPLibrary needs version 2.
- **68k emulator and toolbox**: Apple's 68k emulator, in the ROM image, runs the 68k part of Mac OS, starting with the
  ROM's start code.
- **`boot` 3 and `krnl` 0**: the System file's boot code; from 8.6, on Old World Macs, it loads NanoKernel 2 from
  `krnl` 0 and swaps it in.

## Each path, step by step

The same seven paths as flows, in the grid's order.

<details>
<summary><b>A real New World Mac (iMac, Blue and White G3, G4)</b></summary>

The boot ROM is only Open Firmware; Mac OS comes from a file on the startup disk, and the Trampoline adapts it to the
machine.

```mermaid
flowchart TD
    classDef apple fill:#e6e6e6,stroke:#555,color:#111
    subgraph BROM["1 MB boot ROM"]
        POST["POST"] --> OF3["Open Firmware 3.x<br/>probes PCI, builds the device tree<br/>finds the blessed System Folder"]
    end
    OF3 --> FILE["Mac OS ROM file, type tbxi<br/>CHRP-BOOT: Forth script, Trampoline,<br/>parcels, 4 MB toolbox image"]
    FILE -->|"Forth script loads the ELF"| TRAMP["Trampoline, real mode<br/>reads the tree through the client interface<br/>picks and prepares parcels, flattens the tree<br/>writes ConfigInfo, SystemInfo, HWInfo, page map<br/>quiesce: Open Firmware leaves"]
    TRAMP --> NK["NanoKernel from the file<br/>version 1 in files 1.x<br/>version 2 from 1.7.1: 2.21 in 6.1, 2.27 in 8.8<br/>MMU on, logical not physical"]
    NK --> EMU["68k emulator"]
    EMU --> TB["68k toolbox start<br/>Name Registry from the flattened tree<br/>parcels: StartLib, MotherBoardHAL, USB..."]
    TB --> B3["System file, boot 3"]
    B3 --> FIN["Extensions, Process Manager, Finder"]
    class POST,OF3,FILE,TRAMP,NK,EMU,TB,B3,FIN apple
```

</details>

<details>
<summary><b>Blue: its own kernel, Apple's ROM file (iMac tree)</b></summary>

Blue ([mcbridet/Blue](https://github.com/mcbridet/Blue), AGPL-3.0, read and run only) skips Open Firmware and the
Trampoline: it builds the boot info, the device tree and the kernel's records in C, and serves NanoKernel 2's interface
natively. Apple's ROM file still brings the toolbox, the 68k emulator and the parcels. Its speed at boot comes mostly
from its clock: guest time runs 10× faster than the host's until the Finder idles (`src/nk.c:1966`, "fast start").

```mermaid
flowchart TD
    classDef apple fill:#e6e6e6,stroke:#555,color:#111
    classDef other fill:#e2d4f0,stroke:#6b3fa0,color:#111
    DISK["Startup disk: the Mac OS ROM file<br/>in the blessed System Folder"] --> BI["Boot info written by Blue<br/>an iMac,1 tree in C (src/bootinfo.c):<br/>Heathrow-like mac-io, davbus/Burgundy,<br/>its own PCI disk and display nodes, /chosen bootpath"]
    BI --> NK["Blue's own NanoKernel 2, native<br/>kernel calls in C: exceptions,<br/>alternate contexts, MP Services"]
    JIT["PowerPC JIT to the host<br/>block linking, fastmem"] -.-> NK
    CLK["Fast start: guest time 10x<br/>until the Finder idles"] -.-> NK
    NK --> EMU["Apple's 68k emulator<br/>from the ROM file, JIT-compiled"]
    EMU --> TB["68k toolbox start<br/>Apple's parcels and drivers<br/>on modelled chips"]
    TB --> B3["System file, boot 3"]
    B3 --> FIN["Finder 9.1 in 2.2 s headless<br/>9.2.2 with a modified ROM file"]
    class DISK,EMU,TB,B3,FIN apple
    class BI,NK,JIT,CLK other
```

</details>

<details>
<summary><b>The probe's New World route: 9.1 usable</b></summary>

Apple's file, Trampoline and kernel, with Open Firmware faked once and the result moved to SheepShaver's identity
layout ([details](macos9-nanokernel2.md#apples-trampoline-behind-a-fake-open-firmware-probe-2026-12-01); since
2026-12-02, [input, sound and the startup disk](macos9-nanokernel2.md#91-in-use-input-power-sound-startup-disk-probe-2026-12-02)).

```mermaid
flowchart TD
    classDef apple fill:#e6e6e6,stroke:#555,color:#111
    classDef sheep fill:#cfe3f7,stroke:#2b6cb0,color:#111
    classDef probe fill:#fbd9a8,stroke:#c46a00,color:#111
    FILE["Mac OS ROM file 6.1<br/>from the 9.1 CD's System Folder"] --> SCRIPT["The Forth script's work, done natively<br/>parcels to rom-phys, toolbox image, ELF"]
    SCRIPT --> FOF["Fake Open Firmware<br/>a dozen client services<br/>tree of a Blue and White G3:<br/>Grackle, Heathrow, Cuda, NVRAM, RTC,<br/>davbus/Burgundy, okapia,cd and okapia,disk"]
    FOF --> TRAMP["Apple's Trampoline, run once<br/>prepares the parcels, flattens the tree"]
    TRAMP --> GRAFT["Graft: its products kept<br/>tree and parcels at 0x64000000, interrupt tables<br/>records rebuilt for identity: page map,<br/>SystemInfo, ProcessorInfo, HWInfo, r7 = RTAS"]
    GRAFT --> NK2["NanoKernel 2.21 from 6.1, under kpx<br/>or the jit-ppc JIT (experiment)<br/>one translation routine answered by identity"]
    HEATH["Heathrow register model<br/>under Apple's own handler, kind 0x0A"] -.-> NK2
    NK2 --> EMU["68k emulator<br/>SheepShaver's copy, for EMUL_OPs"]
    EMU --> TB["68k toolbox start<br/>SheepShaver's patches moved<br/>mach 406, drivers in ndrv -20181"]
    FIX1["scsiResult written by the fake SCSI Manager"] -.-> TB
    FIX2["Placeholder at ExpandMem+0x294<br/>for the USB shims"] -.-> TB
    FIX4["Driver installer: SheepShaver's and the ROM's both run<br/>14 ROM patch sites and 3 resource patches kept"] -.-> TB
    FIX6["StartLib finds the boot drive:<br/>PRAM patch back, bootpath names a node,<br/>DriverGestalt nmrg, intf, dvrf, ofpt"] -.-> TB
    TB --> B3["System file, boot 3"]
    B3 --> FIN["Finder 9.1: SheepShaver's video, input,<br/>Shut Down, Restart, shared folder, sound"]
    FIX3["NQDMisc refuses a null TVECT"] -.-> FIN
    FIX5["A 60 Hz VBL task does OP_IRQ's work<br/>Cuda power commands end or restart the run<br/>Burgundy + DBDMA model for 9.1's .DAVAudio"] -.-> FIN
    class FILE,TRAMP,NK2,B3 apple
    class EMU,TB sheep
    class SCRIPT,FOF,GRAFT,HEATH,FIX1,FIX2,FIX3,FIX4,FIX5,FIX6 probe
    class FIN apple
```

</details>

<details>
<summary><b>SheepShaver, as Okapia runs it today (9500 ROM)</b></summary>

No firmware, no MMU: SheepShaver patches the ROM, starts its NanoKernel 1 with logical equal to physical, and replaces
the hardware by native operations (EMUL_OPs). It keeps version 1 under every System.

```mermaid
flowchart TD
    classDef apple fill:#e6e6e6,stroke:#555,color:#111
    classDef sheep fill:#cfe3f7,stroke:#2b6cb0,color:#111
    classDef stop fill:#f8c9c4,stroke:#c0392b,color:#111
    HOST["Okapia loads the 4 MB TNT ROM<br/>or a New World 1.x file, decoded"] --> PATCH["PatchROM, rom_patches.cpp<br/>ConfigInfo addresses, no SR/BAT/SDR set-up<br/>no virtual-to-physical translation<br/>emulator's kernel calls redirected<br/>UniversalInfo like a 9500, fake SCSI Manager"]
    PATCH -->|"no HWInit, no Open Firmware"| NK1["NanoKernel 1 in the ROM, patched<br/>kpx enters at ROM+0x310000<br/>logical = physical, no MMU"]
    IRQ["Host interrupts: HandleInterrupt<br/>flags in version 1's KernelData"] -.-> NK1
    NK1 --> EMU["68k emulator"]
    EMU --> TB["68k toolbox start + EMUL_OPs<br/>disk, CD, video, ADB, sound, Ethernet by the host<br/>Name Registry: video and ethernet nodes added"]
    TB --> B3["System file, boot 3<br/>krnl load turned into no-ops<br/>rsrc_patches.cpp:156"]
    B3 -->|"7.5.2 to 9.0.4"| FIN["Finder, on NanoKernel 1"]
    B3 -->|"9.1 and later"| STOP["boot 3 + 0x424: MPLibrary<br/>needs NanoKernel 2"]
    class HOST,PATCH,IRQ sheep
    class NK1,EMU,TB,B3,FIN apple
    class STOP stop
```

</details>

<details>
<summary><b>The probe's Old World route: NanoKernel 2 cold-started (begun)</b></summary>

The System's own kernel, started directly on the ROM Okapia already uses, without version 1 underneath
([details](macos9-nanokernel2.md#the-systems-krnl-0-on-an-old-world-rom)).

```mermaid
flowchart TD
    classDef apple fill:#e6e6e6,stroke:#555,color:#111
    classDef sheep fill:#cfe3f7,stroke:#2b6cb0,color:#111
    classDef probe fill:#fbd9a8,stroke:#c46a00,color:#111
    classDef stop fill:#f8c9c4,stroke:#c0392b,color:#111
    ROM["9500 ROM, TNT<br/>PatchROM as today"] --> LAY["krnl 0 from System 9.1<br/>NanoKernel 2.21<br/>laid over ROM+0x310000"]
    LAY --> NK2["Builtin init, cold<br/>the ROM's own ConfigInfo<br/>interrupt handler kind 2, TNT"]
    GC["Grand Central glue<br/>VIA unmasked at a PC, stwbrx routed"] -.-> NK2
    NK2 --> EMU["68k emulator"]
    EMU --> TB["9500's 68k toolbox start<br/>SheepShaver's patches and drivers as today"]
    TB --> CD["CD chosen, BootDrive 1"]
    CD --> STOP["MPLibrary calls trap AA6B, not installed<br/>SysError 12 at Ticks 130"]
    STOP -.->|"next: who installs AA6B"| B3["boot 3 ... Finder?"]
    class LAY,NK2,EMU apple
    class ROM,TB sheep
    class GC probe
    class STOP stop
```

</details>

<details>
<summary><b>DingusPPC: Apple's firmware on emulated chips (Beige G3; Blue and White G3)</b></summary>

DingusPPC ([dingusdev/dingusppc](https://github.com/dingusdev/dingusppc), read, not copied) emulates the machine from
below: the CPU with its MMU, the chips, and Apple's own ROM and Open Firmware unpatched. Okapia uses a local build as an
oracle ([oracle notes](macos9-nanokernel2.md#a-dingusppc-oracle)).

```mermaid
flowchart TD
    classDef apple fill:#e6e6e6,stroke:#555,color:#111
    classDef other fill:#e2d4f0,stroke:#6b3fa0,color:#111
    classDef stop fill:#f8c9c4,stroke:#c0392b,color:#111
    CPU["Interpreter with an emulated MMU<br/>Grackle, Heathrow, Cuda, ATA,<br/>Screamer or Burgundy, DBDMA, video cards"] --> ROM
    subgraph ROM["Beige G3: Apple's 4 MB ROM, unpatched"]
        OF["HWInit + Open Firmware 2<br/>the real device tree"] --> NK1["NanoKernel 1, MMU on"]
        NK1 --> TB["68k toolbox start<br/>Apple's ATA, sound and video drivers"]
    end
    TB --> B3["System file, boot 3<br/>krnl 0: NanoKernel 2"]
    B3 --> FIN["Finder 9.1 and 9.2.2<br/>Ticks 1726, deterministic mode"]
    CPU --> BW["Blue and White G3: boot ROM 3.1.1f4<br/>Open Firmware 3 loads the ROM file,<br/>Apple's Trampoline runs for real"]
    BW --> STOP["SysError 10 at Ticks 107<br/>USB shims call a null hook:<br/>no USB controller modelled"]
    class OF,NK1,TB,B3,FIN,BW apple
    class CPU other
    class STOP stop
```

</details>

<details>
<summary><b>A real Old World Mac (9500, Beige G3)</b></summary>

The motherboard ROM holds everything up to the toolbox; the System brings NanoKernel 2.

```mermaid
flowchart TD
    classDef apple fill:#e6e6e6,stroke:#555,color:#111
    subgraph ROM["4 MB motherboard ROM"]
        HW["HWInit<br/>chips, memory banks"] --> OF["Open Firmware 1.0.5 / 2.x (PCI models)<br/>probes PCI, builds the device tree<br/>boot-command mac-boot"]
        OF --> CI["ConfigInfo, complete in the ROM<br/>page map, segments, BATs<br/>interrupt handler kind: TNT 2, Gossamer 7"]
        CI --> NK1["NanoKernel 1<br/>MMU on"]
        NK1 --> EMU["68k emulator"]
        EMU --> TB["68k toolbox start<br/>Name Registry from the device tree<br/>ROM and PCI card drivers"]
    end
    TB --> B3["Startup disk: System file, boot 3"]
    B3 -->|"7.5 to 8.5"| FIN["Extensions, Process Manager, Finder"]
    B3 -->|"8.6 to 9.2.2"| KRNL["krnl 0 = NanoKernel 2<br/>NKReplacementInit takes over<br/>version 1's data through sprg0"]
    KRNL --> FIN
    class HW,OF,CI,NK1,EMU,TB,B3,KRNL,FIN apple
```

</details>
