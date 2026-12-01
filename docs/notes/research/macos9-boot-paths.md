# Mac OS boot paths: Old World, New World, SheepShaver and the probe

> Diagrams, 2026-12-01, for [Mac OS 9.1 to 9.2.2](macos9-nanokernel2.md). They follow a cold start from power-on to
> the Finder, five ways: on a real Old World Mac, on a real New World Mac, under SheepShaver as Okapia runs it today,
> and on the probe's two routes to NanoKernel 2. Colours: Apple's code as shipped (grey), SheepShaver and Okapia
> (blue), the probe's additions (orange), where a path stops (red).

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

## 1. A real Old World Mac (9500, Beige G3)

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

## 2. A real New World Mac (iMac, Blue and White G3, G4)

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

## 3. SheepShaver, as Okapia runs it today (9500 ROM)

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

## 4. The probe's New World route: 9.1 at the Finder

Apple's file, Trampoline and kernel, with Open Firmware faked once and the result moved to SheepShaver's identity
layout ([details](macos9-nanokernel2.md#apples-trampoline-behind-a-fake-open-firmware-probe-2026-12-01)).

```mermaid
flowchart TD
    classDef apple fill:#e6e6e6,stroke:#555,color:#111
    classDef sheep fill:#cfe3f7,stroke:#2b6cb0,color:#111
    classDef probe fill:#fbd9a8,stroke:#c46a00,color:#111
    FILE["Mac OS ROM file 6.1<br/>from the 9.1 CD's System Folder"] --> SCRIPT["The Forth script's work, done natively<br/>parcels to rom-phys, toolbox image, ELF"]
    SCRIPT --> FOF["Fake Open Firmware<br/>a dozen client services<br/>tree of a Blue and White G3:<br/>Grackle, Heathrow, Cuda, NVRAM, RTC"]
    FOF --> TRAMP["Apple's Trampoline, run once<br/>prepares the parcels, flattens the tree"]
    TRAMP --> GRAFT["Graft: its products kept<br/>tree and parcels at 0x64000000, interrupt tables<br/>records rebuilt for identity: page map,<br/>SystemInfo, ProcessorInfo, HWInfo, r7 = RTAS"]
    GRAFT --> NK2["NanoKernel 2.21 from 6.1, under kpx<br/>SDR1, segments, SPRGs kept<br/>one translation routine answered by identity"]
    HEATH["Heathrow register model<br/>under Apple's own handler, kind 0x0A"] -.-> NK2
    NK2 --> EMU["68k emulator<br/>SheepShaver's copy, for EMUL_OPs"]
    EMU --> TB["68k toolbox start<br/>SheepShaver's patches moved<br/>mach 406, drivers in ndrv -20181"]
    FIX1["scsiResult written by the fake SCSI Manager"] -.-> TB
    FIX2["Placeholder at ExpandMem+0x294<br/>for the USB shims"] -.-> TB
    TB --> B3["System file, boot 3"]
    B3 --> FIN["Finder 9.1<br/>drawn by Apple's offscreen driver"]
    FIX3["NQDMisc refuses a null TVECT"] -.-> FIN
    class FILE,TRAMP,NK2,B3 apple
    class EMU,TB sheep
    class SCRIPT,FOF,GRAFT,HEATH,FIX1,FIX2,FIX3 probe
    class FIN apple
```

## 5. The probe's Old World route: NanoKernel 2 cold-started (begun)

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

## Who provides what

| | Old World Mac | New World Mac | SheepShaver today | Probe, New World | Probe, Old World |
|---|---|---|---|---|---|
| Firmware | HWInit and Open Firmware in the ROM | Open Firmware 3.x | none | fake client interface, run once | none |
| Device tree | Open Firmware | Open Firmware, flattened by the Trampoline | SheepShaver's Name Registry nodes | the Trampoline's, grafted | SheepShaver's nodes |
| Kernel records | ConfigInfo in the ROM | the Trampoline | ConfigInfo, patched | the Trampoline's, rebuilt for identity | ConfigInfo in the ROM |
| NanoKernel | 1 in the ROM, 2 from `krnl` 0 (8.6+) | the file's (1 or 2) | 1, patched | 2.21 from the file | 2.21 from `krnl` 0 |
| MMU | yes | yes | none, logical = physical | none, identity | none, logical = physical |
| Interrupts | the board's handler | the board's handler | SheepShaver's glue | Apple's Heathrow handler on a model | Apple's TNT handler on a model |
| Devices | chips, ROM and card drivers | chips, parcels, card drivers | EMUL_OPs | EMUL_OPs and parcels | EMUL_OPs |
| Furthest | 9.2.2 (G3) | 9.2.2 | 9.0.4 at the Finder | 9.1 at the Finder | SysError 12, before `boot` 3 ends |
