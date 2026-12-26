'use strict';

const KEYWORDS = new Set([
  'Block','Global','Takes','Produces','Declares','Proves','Implements','Give','Write','Exit','Skip','If','End','Loop','True','False','NOTHING',
  'and','or','not','AND','OR','NOT','XOR','Else','Until','While','Match','When','Use','Return',
  'Record','Enum','Module','Constant','Address','Deref','Pointer','Slice','Ensure','Cast','Null','Array','Extern','Import',
  'Collection','LSL','LSR','As','Try','Fallback','With','Formal_Verification',
  'Given','Guarantees','Guarantees_On_Error','Reads','Writes','Decreasing','Keep','Step_Down','Prove','Trust','Ghost','Old','For_All','Exists','Volatile','Packed','Align','Allocate',
  'Resize','Release','Spawn','Join','In','Where','Default','Drop','Pow','Operator',
  'Lock','Interrupt','Unsafe','Move','Copy','Borrow','Ref',
  'Mut','Generic','Tagged','Inherits','Range','Unique','Wrapping',
  'Big_Endian','Little_Endian','Test','Pio_Program','Set','Wrap_Target',
  'Wrap','Pull','Push','Out','In','Mov','Jmp','Wait','Irq',
  'Side','Priority','Period','Deadline','Stack','Within','Cancel'
]);
const BUILTIN_FUNCTIONS = new Set([
  'Print','Print_Line','Write','Write_Line','Open','Close','Position','Read','Read_All','Seek','Flush','Truncate',
  'Open_File','Close_File','Read_File','Seek_File','Tell_File',
  'Truncate_File','Flush_File','To_String','Min','Max','Pow','Vol_Read_8','Vol_Read_16','Vol_Read_32','Vol_Read_64',
  'Vol_Write_8','Vol_Write_16','Vol_Write_32','Vol_Write_64','Nop','WaitForInterrupt','MemoryBarrier'
]);
const BUILTIN_TYPES = new Set([
  'Signed_8','Signed_16','Signed_32','Signed_64','Unsigned_8','Unsigned_16','Unsigned_32','Unsigned_64',
  'Float_32','Float_64','Boolean','Character','String','Text','String_Builder','File','File_Handle','Task_Handle',
  'TaskHandle','Pointer','Smart_Pointer','Smt_Pointer','Block_Pointer','BlockPointer','Array','Slice','Vector','HMap',
  'Channel','Atomic','Future','Mutex','No_Type','NoType','Volatile_32','Register_32','Pin','Output','Input','Port',
  'Bus','Device','Stream','State_Machine','Alarm','Spinlock','Interpolator','Pio_State_Machine','Serial','Region','Irq'
]);
const BUILTIN_MODULES = new Set([
  'ESP32','GPIO','Gpio','Pio','Uart','Spi','I2c','I2s','Pwm','Adc','Dma','Rmt','Nvs','Touch','Twai',
  'Wifi','Ble','Ota','Net_Esp32','Thread','Sync','Clock','System','Time','Watchdog','Rtc','Sio',
  'Multicore','Usb_Cdc','Flash','Crash','Interp'
]);
const LASM_KEYWORDS = new Set([
  'LASM','Module','Low_Level','Block','Architecture','ABI','Naked','Export','Extern','Produces','Call','Tail_Call','Registers',
  'Register','Implements','End','As','Volatile','Load','Store','Load_Volatile','Store_Volatile','Loop','While',
  'If','Else','Branch','To','Compare','Return','Give','Barrier_DMB','Barrier_DSB','Barrier_ISB','MFence','LFence',
  'SFence','Nop','Wfi','Wfe','Sev','Yield','Halt','Read_SysReg','Write_SysReg','Load_Acquire','Store_Release',
  'Cas','Atomic_Add','Syscall','Constant','Data','Bss','Align','Address','Raw','Count_Leading_Zeros','Pop_Count',
  'Byte_Swap','Rotate_Right','Fma','Crc32','Bitfield','MMIO','Scratch','Preserve','No_Spill','Max_Instructions',
  'Constant_Time','Secret','Select','Section','Symbol','Pinned','Port_In_8','Port_In_16','Port_In_32','Port_Out_8',
  'Port_Out_16','Port_Out_32','Eret','Sret','Mret','Iretq','Cli','Sti','Tlb_Invalidate','Sfence_Vma','Cache_Clean',
  'Invlpg','Lgdt','Lidt','Ltr','Svc','Read_Msr','Write_Msr','Vector_Table','Stride','Entry','Repeat',
  'Low_Level Block','Architecture ARM64','Architecture ARM64 Export','ARM64','ARM','Thumb','Cortex_M0Plus',
  'RP2040','x86_64','x86_32','x86_16','RISCV64','SysV'
]);
const LASM_TYPES = new Set([
  'Unsigned_8','Unsigned_16','Unsigned_32','Unsigned_64','Signed_8','Signed_16','Signed_32','Signed_64',
  'Float_32','Float_64','Float_32x4','Float_64x2','Unsigned_8x16','Unsigned_32x4','Unsigned_64x2','Signed_32x4',
  'Pointer'
]);
const LASM_REGISTERS = new Set([
  ...Array.from({ length: 31 }, (_, i) => `X${i}`),
  ...Array.from({ length: 31 }, (_, i) => `W${i}`),
  ...Array.from({ length: 32 }, (_, i) => `V${i}`),
  ...Array.from({ length: 32 }, (_, i) => `Q${i}`),
  ...Array.from({ length: 32 }, (_, i) => `D${i}`),
  ...Array.from({ length: 32 }, (_, i) => `S${i}`),
  ...Array.from({ length: 16 }, (_, i) => `R${i}`),
  ...Array.from({ length: 8 }, (_, i) => `R${i + 8}`),
  ...Array.from({ length: 16 }, (_, i) => `XMM${i}`),
  ...Array.from({ length: 16 }, (_, i) => `YMM${i}`),
  ...Array.from({ length: 16 }, (_, i) => `ZMM${i}`),
  ...Array.from({ length: 8 }, (_, i) => `A${i}`),
  ...Array.from({ length: 7 }, (_, i) => `T${i}`),
  ...Array.from({ length: 12 }, (_, i) => `S${i}`),
  'SP','LR','XZR','WZR','RAX','RBX','RCX','RDX','RSI','RDI','RBP','RSP','EAX','EBX','ECX','EDX',
  'ESI','EDI','EBP','ESP','AX','BX','CX','DX','SI','DI','BP','ZERO','RA','GP','TP','FP'
]);
const TYPE_ALIASES = new Map();

function tokenize(text) {
  const tokens = [];
  let i = 0, line = 0, character = 0;
  const advance = () => {
    const c = text[i++];
    if (c === '\n') { line++; character = 0; }
    else character++;
    return c;
  };
  while (i < text.length) {
    const c = text[i];
    if (c === ' ' || c === '\t' || c === '\r' || c === '\n') { advance(); continue; }
    if (c === '#' || (c === '/' && text[i + 1] === '/')) {
      while (i < text.length && text[i] !== '\n') advance();
      continue;
    }
    const start = i, startLine = line, startCharacter = character;
    if (c === '"' || c === "'") {
      const quote = advance();
      while (i < text.length) {
        const next = advance();
        if (next === '\\' && i < text.length) { advance(); continue; }
        if (next === quote || next === '\n') break;
      }
      tokens.push({ kind: c === '"' ? 'string' : 'character', value: text.slice(start, i), start, end: i, line: startLine, character: startCharacter });
      continue;
    }
    if (/[A-Za-z_]/.test(c)) {
      advance();
      while (i < text.length && /[A-Za-z0-9_]/.test(text[i])) advance();
      tokens.push({ kind: 'identifier', value: text.slice(start, i), start, end: i, line: startLine, character: startCharacter });
      continue;
    }
    if (/[0-9]/.test(c)) {
      advance();
      while (i < text.length && /[A-Za-z0-9_.]/.test(text[i])) advance();
      tokens.push({ kind: 'number', value: text.slice(start, i), start, end: i, line: startLine, character: startCharacter });
      continue;
    }
    const two = text.slice(i, i + 2);
    if (['..','+=','-=','*=','/=','%=','&=','|=','^=','==','!=','<=','>='].includes(two)) {
      advance(); advance();
      tokens.push({ kind: 'operator', value: two, start, end: i, line: startLine, character: startCharacter });
    } else {
      advance();
      tokens.push({ kind: 'punctuation', value: c, start, end: i, line: startLine, character: startCharacter });
    }
  }
  return tokens;
}

module.exports = {
  KEYWORDS, BUILTIN_TYPES, BUILTIN_FUNCTIONS, BUILTIN_MODULES, LASM_KEYWORDS, LASM_TYPES, LASM_REGISTERS,
  TYPE_ALIASES, tokenize
};
