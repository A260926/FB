// Package fixture builds a small inert ELF image with one cleanup-only LSDA.
package fixture

import "encoding/binary"

func Image(order binary.ByteOrder) []byte {
    raw := make([]byte, 0x3010)
    copy(raw, []byte{0x7f,'E','L','F',2,1,1})
    if order == binary.BigEndian { raw[5] = 2 }
    u16 := func(at int, v uint16) { order.PutUint16(raw[at:at+2], v) }
    u32 := func(at int, v uint32) { order.PutUint32(raw[at:at+4], v) }
    u64 := func(at int, v uint64) { order.PutUint64(raw[at:at+8], v) }
    u16(16,2); u16(18,62); u32(20,1)
    u64(24,0x401000); u64(32,64); u64(40,0x100)
    u16(52,64); u16(54,56); u16(56,1); u16(58,64); u16(60,5); u16(62,1)
    u32(64,1); u32(68,5); u64(72,0); u64(80,0x400000); u64(88,0x400000)
    u64(96,uint64(len(raw))); u64(104,uint64(len(raw))); u64(112,0x1000)
    names := []byte("\x00.shstrtab\x00.text\x00.eh_frame\x00.gcc_except_table\x00")
    copy(raw[0x300:],names)
    section := func(i int, name, typ uint32, flags, va, off, size, align uint64) {
        at:=0x100+64*i
        u32(at,name);u32(at+4,typ);u64(at+8,flags);u64(at+16,va)
        u64(at+24,off);u64(at+32,size);u64(at+48,align)
    }
    section(1,1,3,0,0,0x300,uint64(len(names)),1)
    section(2,11,1,6,0x401000,0x1000,16,16)
    section(3,17,1,2,0x402000,0x2000,52,8)
    section(4,27,1,2,0x403000,0x3000,8,1)
    for i:=0;i<16;i++ {raw[0x1000+i]=0x90}
    // DWARF32 CIE: version 1, zLR, L/R pcrel sdata4, CFA r7+8.
    u32(0x2000,20)
    copy(raw[0x2004:],[]byte{0,0,0,0,1,'z','L','R',0,1,0x78,16,2,0x1b,0x1b,0x0c,7,8,0,0})
    // One FDE points back to the CIE and to the LSDA at 0x403000.
    u32(0x2018,20); u32(0x201c,28)
    deltaPC:=int32(0x401000-0x402020)
    u32(0x2020,uint32(deltaPC));u32(0x2024,16);raw[0x2028]=4
    u32(0x2029,0x403000-0x402029)
    // omitted LPStart/type table, ULEB callsite [0,16), landing pad +8, cleanup.
    copy(raw[0x3000:],[]byte{0xff,0xff,1,4,0,16,8,0})
    return raw
}

// SplitBases is an independent, hand-computed address witness. This only writes
// bytes; it does not parse frames or implement exception recovery.
// Function [0x1000,0x1100), LPStart 0x1080, call-site +0x10 length 0x10,
// landing +0x20 => protected [0x1010,0x1020), landing 0x10a0.
func SplitBases(order binary.ByteOrder) []byte {
    raw := Image(order)
    order.PutUint64(raw[24:32], 0x1000)
    order.PutUint64(raw[80:88], 0) // PT_LOAD VA matches file offsets
    order.PutUint64(raw[88:96], 0)
    order.PutUint64(raw[0x190:0x198], 0x1000) // .text VA
    order.PutUint64(raw[0x1a0:0x1a8], 0x100) // .text size
    order.PutUint64(raw[0x1d0:0x1d8], 0x2000) // .eh_frame VA
    order.PutUint64(raw[0x210:0x218], 0x3000) // LSDA VA
    order.PutUint64(raw[0x220:0x228], 16) // LSDA size
    delta := int32(0x1000 - 0x2020)
    order.PutUint32(raw[0x2020:0x2024], uint32(delta))
    order.PutUint32(raw[0x2024:0x2028], 0x100)
    order.PutUint32(raw[0x2029:0x202d], 0x3000-0x2029)
    // LPStart absptr; no type table; ULEB call-site table; implicit cleanup.
    raw[0x3000] = 0
    order.PutUint64(raw[0x3001:0x3009], 0x1080)
    copy(raw[0x3009:], []byte{0xff, 1, 4, 0x10, 0x10, 0x20, 0})
    return raw
}
