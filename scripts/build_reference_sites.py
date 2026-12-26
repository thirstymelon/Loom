#!/usr/bin/env python3
"""Generate static API catalogs from checked-in Loom module declarations."""
from html import escape
from pathlib import Path
import re
ROOT = Path(__file__).resolve().parents[2]
CSS = "body{margin:0;background:#0d1117;color:#c9d1d9;font:16px/1.65 system-ui,sans-serif}header,main{max-width:1100px;margin:auto;padding:22px}header{border-bottom:1px solid #30363d}nav{display:flex;gap:16px;flex-wrap:wrap}a{color:#79c0ff}.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(260px,1fr));gap:12px}.card,.hero{display:block;background:#161b22;border:1px solid #30363d;border-radius:8px;padding:16px;margin:12px 0}h1,h2,h3{color:#f0f6fc}pre{white-space:pre-wrap;overflow-wrap:anywhere;background:#090d13;padding:12px;border-radius:6px;color:#d2a8ff}.muted{color:#8b949e}table{width:100%;border-collapse:collapse;margin:10px 0}th,td{text-align:left;vertical-align:top;border:1px solid #30363d;padding:8px}th{background:#21262d}code{overflow-wrap:anywhere}"
DESC = {"Gpio":"Digital pin routing, direction, pulls, reads, and output levels.","GPIO":"ESP32 digital pin routing, direction, pulls, reads, and output levels.","Uart":"Asynchronous serial setup and byte or text transfers.","Spi":"SPI controller setup and peripheral transfers.","I2c":"I²C controller setup and device reads and writes.","Adc":"Analog input configuration and sample conversion.","Pwm":"Hardware pulse-width modulation setup and duty control.","Dma":"Peripheral and memory transfers through DMA.","Time":"Monotonic time, delays, and hardware alarms.","Clock":"Clock-tree information and configuration.","System":"Interrupt controls, sleep, reset, and device information.","Watchdog":"Watchdog configuration, feeding, and reboot status.","Sync":"Target synchronization, mutex, and channel operations.","Thread":"Target task and core helpers.","Usb_Cdc":"USB serial device and byte or text transfers.","Pio":"RP2040 programmable I/O programs and state machines.","Multicore":"RP2040 second-core launch and inter-core communication.","Interp":"RP2040 hardware interpolators.","Rtc":"Real-time clock operations.","Wifi":"ESP32 Wi-Fi station and access-point operations.","Ble":"ESP32 Bluetooth Low Energy operations.","Nvs":"ESP32 persistent key-value storage.","Ota":"ESP32 firmware update partition operations.","Touch":"ESP32 capacitive touch inputs.","Rmt":"ESP32 remote-control peripheral operations.","Twai":"ESP32 TWAI controller operations.","I2s":"I²S audio controller operations.","Crash":"Runtime crash record and diagnostics.","RP2040":"RP2040 register and device definitions.","STM32F411":"STM32F411 register and device definitions."}
ACTION = {
    "From_Pins":"Create a peripheral handle from the selected signal pins.", "From_Pin":"Create a typed pin or peripheral handle from a board pin number.",
    "Init":"Initialize the peripheral and its target registers. Check the returned status before using it.",
    "Init_Advanced":"Initialize with the explicit timing, mode, or pin configuration declared by this overload.",
    "Init_Output":"Configure the receiver pin as a digital output.", "Init_Output_With_State":"Configure an output and set its initial level before normal operation.",
    "Init_Input":"Configure the receiver pin as a digital input.", "Configure_Input":"Apply input mode and the requested electrical configuration.",
    "Set_Pulls":"Choose the pin's internal pull-up, pull-down, or disabled state.", "Configure_Pulls":"Apply the specified internal pull configuration.",
    "Write":"Drive the output or transmit the supplied value. Follow the declared argument type and check any returned status.",
    "Read":"Sample the peripheral and return the value in the declared result type.", "Read_Raw":"Return an unscaled hardware sample; apply calibration or conversion before treating it as a physical unit.",
    "Read_MV":"Convert an analog reading to millivolts using the BSP conversion path.", "Read_Temp_C":"Read or convert the target's temperature sensor to degrees Celsius.",
    "Toggle":"Invert the current output level. Use only after the pin has been configured as an output.",
    "High":"Set the output to its active high level.", "Low":"Set the output to its inactive low level.", "Deinit":"Disable or release the peripheral resources acquired during initialization.",
    "Set_Frequency":"Configure the peripheral's operating frequency. Check the effective value with its Frequency accessor if available.",
    "Frequency":"Read the currently configured or calculated operating frequency.", "Set_Duty":"Set the PWM duty cycle using the scale documented by the declaration and target implementation.",
    "Set_Level":"Set the output compare level. Confirm the wrap/range configuration before writing a level.", "Set_Enabled":"Enable or disable the peripheral output or state machine.",
    "Sleep_MS":"Pause the current execution context for the requested number of milliseconds.", "Sleep_US":"Pause the current execution context for the requested number of microseconds.",
    "Now_US":"Read the monotonic microsecond clock. Use differences for elapsed time and account for counter wrap where applicable.",
    "Now_MS":"Read the monotonic millisecond clock. Use differences for elapsed time rather than wall-clock dates.",
    "Alarm_Set":"Schedule a hardware alarm using the requested timestamp or delay; retain and clear its returned alarm identifier as required.",
    "Alarm_Clear":"Cancel a previously scheduled hardware alarm.", "Yield":"Give another runnable task or execution context an opportunity to run.",
    "Core_ID":"Return the identifier of the core currently executing this code.", "Task_ID":"Return the current runtime task identifier.",
    "Acquire":"Acquire the synchronization object and protect the shared state until the matching unlock.", "Unlock":"Release a lock previously acquired by this execution context.",
    "Send":"Send one value through the channel. Use the result to distinguish success from a full or unavailable channel.",
    "Try_Send":"Attempt a nonblocking channel send; handle the false/failure result without assuming delivery.", "Receive":"Receive a channel value; check availability or blocking behavior before using it.",
    "Count":"Return the number of queued items or available entries.", "Is_Empty":"Report whether the queue currently contains no values.", "Is_Full":"Report whether the queue can accept another value.",
    "Feed":"Refresh the watchdog deadline. Call at a point that demonstrates the system is making progress.", "Update":"Update watchdog timing or state according to the declared configuration.",
    "Enable":"Enable the target watchdog with the configured deadline.", "Reboot":"Request a watchdog-controlled reboot.",
    "Get_DateTime":"Read the current RTC calendar fields.", "Set_DateTime":"Set RTC calendar fields after validating ranges and calendar values.",
    "Transfer":"Exchange bytes with the attached device and return received data. Respect the peripheral's configured mode and chip-select timing.",
    "Transfer_Byte":"Exchange one byte and return the simultaneously received byte.", "Write_Byte":"Transmit one byte to the peripheral.", "Read_Byte":"Read one byte from the peripheral; some buses require a preceding address or command phase.",
    "Write_Reg":"Write a register value to the device at the configured address.", "Read_Reg":"Read a register value from the device at the configured address.",
    "Write_Bytes":"Transmit a byte sequence; check the bus result and device-specific maximum transfer length.", "Read_Bytes":"Read a byte sequence into the supplied destination; check the reported transfer count.",
    "Write_Reg_Bytes":"Write a byte sequence beginning at a device register address.", "Read_Reg_Bytes":"Read a byte sequence beginning at a device register address.",
    "Wait":"Wait for the transfer or hardware condition to complete. Use a timeout or known progress condition where available.",
    "Wait_Complete":"Wait for a DMA transfer to complete before reading or reusing its buffers.", "Abort":"Stop an active transfer and verify the channel is no longer using its buffers.",
    "Transmit":"Start or perform a DMA transmit from the supplied source buffer.", "Receive":"Start or perform a DMA receive into the supplied destination buffer.",
}

def api_note(name):
    if name in ACTION: return ACTION[name]
    # Give otherwise undocumented operations a readable, honest description
    # without pretending to know semantics that are only defined by hardware.
    words = re.sub(r"_+", " ", name)
    if name.startswith(("Get_", "Is_", "Has_", "Can_")): return f"Inspect {words[4:].lower()} and return the value declared by the signature. Treat the returned type as authoritative."
    if name.startswith(("Set_", "Enable_", "Disable_", "Clear_", "Reset_", "Configure_")): return f"Apply the {words[words.find(' ')+1:].lower()} configuration described by the arguments. Review the target register and valid value range before use."
    if name.startswith(("Encode_", "Make_", "Build_")): return f"Construct the {words[words.find(' ')+1:].lower()} representation. Validate input ranges before passing the result to hardware."
    return f"Perform the {words.lower()} operation described by this declaration. Use the exact parameter and result types below, and consult the linked source location for target-specific behavior."

def details(kind, name, header, module):
    joined = "\n".join(header)
    takes = re.search(r"\bTakes\b(.*?)(?=\bProduces\b|\b(?:Declares|Proves|Implements|End)\b|$)", joined, re.S)
    params = re.findall(r"(?:^|\n)\s*(?:Mut\s+)?([A-Za-z_][A-Za-z_0-9]*)\s*:\s*([^\n]+)", takes.group(1)) if takes else []
    table = ""
    if params:
        rows = "".join(f"<tr><td><code>{escape(n)}</code></td><td><code>{escape(t.strip())}</code></td><td>Supply a value of this exact Loom type; <code>This</code> is the mutable or read-only receiver as declared.</td></tr>" for n,t in params)
        table = f'<h4>Parameters</h4><table><thead><tr><th>Name</th><th>Type</th><th>How to read it</th></tr></thead><tbody>{rows}</tbody></table>'
    return table

FLOW = {
    "GPIO": ("Pin lifecycle", ["From_Pin → select a pin constant", "Init_Output / Init_Input → choose direction", "Set_Pulls → configure idle input level when needed", "Write / High / Low / Toggle → drive an output", "Read → sample an input", "Deinit → release the pin when supported"]),
    "Gpio": ("Pin lifecycle", ["From_Pin or a board constant → select a pin", "Init_Output / Init_Input → choose direction", "Set_Pulls → configure idle input level when needed", "Write / High / Low / Toggle → drive an output", "Read → sample an input", "Deinit → release the pin when supported"]),
    "Uart": ("Serial lifecycle", ["From_Pins → bind TX and RX", "Init / Init_Advanced → set framing and pins", "Set_Baud → match the peer device", "Write_Str / Write_Byte → transmit", "Is_Readable / Available → check input", "Read_Byte → consume input", "Deinit → stop using the controller"]),
    "I2c": ("I²C transaction", ["From_Pins → choose SDA and SCL", "Init → initialize the controller", "Set_Frequency → choose a supported bus speed", "Read_Reg / Write_Reg → use the device register map", "Read_Bytes / Write_Bytes → transfer a payload", "Deinit → release the controller"]),
    "Spi": ("SPI transaction", ["From_Pins → choose clock and data pins", "Init / Init_Advanced → set mode and controller", "Set_Frequency → stay within the peripheral rating", "Transfer / Transfer_Byte → exchange data", "Write_Byte / Read_Byte → one-direction helpers", "Deinit → release the controller"]),
    "Adc": ("Analog measurement", ["From_Pin → select an ADC-capable pin", "Init / Init_Adc → initialize hardware", "Init_Pin → configure the analog input", "Read_Raw → obtain the sample count", "Read_MV → use the BSP's millivolt conversion when available", "Scale/calibrate for your reference and sensor"]),
    "Pwm": ("PWM output", ["From_Pin → select a timer-capable output", "Init → initialize timer/channel", "Set_Frequency → choose carrier frequency", "Set_Duty or Set_Level → set output", "Set_Enabled → start or stop output", "Verify range and timer sharing in the source and MCU manual"]),
    "Dma": ("DMA transfer", ["Init → prepare channel/controller", "Transmit or Receive → start a buffer transfer", "Is_Busy → observe active state", "Wait / Wait_Complete → ensure completion", "Abort → stop a transfer if supported", "Do not reuse either buffer until completion or abort"]),
    "Time": ("Timing", ["Now_US / Now_MS → read monotonic time", "Subtract timestamps → compute elapsed time", "Sleep_US / Sleep_MS → make a coarse blocking delay", "Alarm_Set → schedule target alarm", "Alarm_Clear → cancel an alarm", "Use hardware timers for precise periodic work"]),
    "Clock": ("Clock setup", ["Read current source and bus frequencies", "Set oscillator/PLL inputs only when the target supports it", "Configure before depending on peripheral baud/timing", "Enable_Peripheral before accessing gated hardware", "Re-check derived frequencies after a change"]),
    "Watchdog": ("Watchdog policy", ["Enable with an intentional deadline", "Feed only at a meaningful progress checkpoint", "Use Caused_Reboot or scratch state for diagnosis", "Do not feed unconditionally from an interrupt", "Test reset behavior on hardware"]),
    "Sync": ("Shared data", ["Initialize a mutex or channel", "Acquire / Lock before touching shared mutable state", "Unlock on every exit path", "Use Try_Send when a nonblocking path is required", "Check Count / Is_Empty / Is_Full before interpreting availability"]),
    "Thread": ("Execution context", ["Use Yield to let other work proceed", "Sleep_MS for cooperative delays", "Use Core_ID / Task_ID for diagnostics", "Protect shared state with the synchronization API", "Do not assume a task API exists on every bare-metal target"]),
    "Wifi": ("Wi-Fi station flow", ["Initialize the radio", "Start_Sta or Start_Ap", "Connect or configure the access point", "Check Is_Connected and each status", "Stop when radio use is complete", "Keep credentials out of checked-in source"]),
    "Ble": ("Bluetooth LE flow", ["Initialize the controller", "Set a name and configure GATT/advertising", "Start advertising or scanning", "Handle received/connection events", "Stop radio activity when finished", "Check status returns and chip support"]),
    "Nvs": ("Persistent storage", ["Initialize NVS in the application startup path", "Validate key names and value sizes", "Check write/commit errors", "Version stored data for upgrades", "Do not store secrets without an appropriate protection design"]),
    "Ota": ("Firmware update flow", ["Begin an update and check status", "Write bounded chunks in order", "Finish and verify the image", "Mark valid only after health checks", "Use rollback on a failed update", "Transport security alone does not establish image authenticity"]),
    "Pio": ("PIO state machine", ["Encode or provide the instruction program", "Load_Program into available instruction memory", "Configure pin mappings, shift mode, and clock divider", "SM_Init_Default then configure state", "Enable only after setup", "Use Put/Get with FIFO full/empty checks"]),
    "Multicore": ("Second core", ["Define which core owns each resource", "Use FIFO or a synchronization primitive for handoff", "Launch_Core1 after shared state is initialized", "Check FIFO ready/data before push/pop", "Avoid unprotected concurrent peripheral access"]),
    "Rtc": ("Calendar clock", ["Initialize the RTC", "Validate calendar field ranges", "Set_DateTime when time source is known", "Get_DateTime to read wall-clock fields", "Use monotonic Time for durations"]),
    "Usb_Cdc": ("USB CDC", ["Initialize the device/runtime where required", "Wait for Is_Configured before expecting a host", "Available → check pending input", "Read_Byte / Write_Str → exchange data", "Handle disconnect and short/nonblocking operations"]),
    "Touch": ("Capacitive touch", ["Initialize a supported touch channel", "Read_Raw repeatedly under stable conditions", "Measure baseline/noise for the actual board", "Choose an application threshold with hysteresis", "Recalibrate when environment changes"]),
    "Twai": ("CAN/TWAI", ["Initialize controller and transceiver pins", "Match bitrate and bus termination", "Send_Std only with a valid identifier/payload", "Check controller status and errors", "Test on a correctly terminated bus"]),
    "I2s": ("I²S audio", ["Select peripheral pins and master/slave role", "Initialize sample format and clocking", "Write_Sample with correctly formatted samples", "Keep clock rates matched to the audio peer", "Validate output with the actual codec/board"]),
}

def flow_html(module):
    title, steps = FLOW.get(module, ("Using this module", ["Read the type and enum declarations first", "Initialize resources before operations that need hardware", "Use the parameter table and invocation pattern for each block", "Check returned errors and status values", "Release or stop resources when the module exposes a cleanup call"]))
    return f'<section class="hero"><h2>{escape(title)}: a practical sequence</h2><ol>' + "".join(f"<li>{escape(s)}</li>" for s in steps) + '</ol></section>'
def parse(path):
    lines=path.read_text(encoding="utf-8").splitlines(); module=path.stem; items=[]; docs=[]; i=0
    for line in lines:
        m=re.match(r"\s*Module\s+(\w+)",line)
        if m: module=m.group(1); break
    while i<len(lines):
        s=lines[i].strip()
        if s.startswith("///"): docs.append(s[3:].strip()); i+=1; continue
        m=re.match(r"\s*(?:(?:Tagged|Packed|Generic|Big_Endian|Little_Endian)\s+)*(Block|Record|Enum|Constant)\s+(\w+)(.*)$",lines[i])
        if not m:
            if s and not s.startswith("#"): docs=[]
            i+=1; continue
        kind,name,tail=m.groups(); header=[s]; line_no=i+1; i+=1
        if kind=="Block" and name=="Global":
            in_declares=False
            while i<len(lines) and not re.match(r"\s*End\s+Global\b",lines[i]):
                field=lines[i].strip()
                if re.match(r"Declares\b",field): in_declares=True
                elif re.match(r"Implements\b|Proves\b",field): in_declares=False
                elif in_declares and re.match(r"[A-Za-z_][A-Za-z_0-9]*\s*:",field):
                    items.append(("State",field.split(":",1)[0].strip(),[field],i+1,"Module-level state declared in Block Global."))
                i+=1
            if i<len(lines): i+=1
            docs=[]
            continue
        if kind=="Block" and name!="Global" and not re.search(r"\b(?:Declares|Proves|Implements|End)\b",tail):
            while i<len(lines) and not re.match(r"\s*(?:Declares|Proves|Implements|End)\b",lines[i]):
                if lines[i].strip() and not lines[i].lstrip().startswith("#"): header.append(lines[i].strip())
                i+=1
        elif kind!="Block":
            while i<len(lines) and not re.match(r"\s*End\b",lines[i]):
                if lines[i].strip() and not lines[i].lstrip().startswith("#"): header.append(lines[i].strip())
                i+=1
        items.append((kind,name,header,line_no," ".join(docs)))
        docs=[]
    return module,items
def shell(title,intro,body,home="index.html",tutorial="tutorials.html",api="api.html"):
    return f'<!doctype html><html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>{escape(title)}</title><style>{CSS}</style></head><body><header><nav><a href="{escape(home)}">Home</a><a href="{escape(tutorial)}">Tutorials</a><a href="{escape(api)}">API reference</a><a href="https://github.com/thirstymelon/Loom">Loom compiler</a></nav><h1>{escape(title)}</h1><p>{escape(intro)}</p></header><main>{body}</main></body></html>'
def call_shape(module, item):
    kind,name,header,_,_=item
    joined=" ".join(header)
    takes=re.search(r"\bTakes\b(.*?)(?=\bProduces\b|\b(?:Declares|Proves|Implements|End)\b|$)",joined)
    params=re.findall(r"\b([A-Za-z_][A-Za-z_0-9]*)\s*:",takes.group(1)) if takes else []
    receiver=params[0] if params and params[0] in ("This", "Self") else ""
    args=", ".join(params[1:] if receiver else params)
    produces=re.search(r"\bProduces\s+(.+?)(?=\b(?:Declares|Proves|Implements|End)\b|$)",joined)
    call=f"Receiver.{name}({args})" if receiver else f"{module}.{name}({args})"
    return (f"Result = {call}" if produces else call), (produces.group(1).strip() if produces else "")
def parameter_names(signature):
    return ", ".join(re.findall(r"([A-Za-z_][A-Za-z_0-9]*)\s*:",signature))
def make_site(repo,title,pattern,tutorial):
    docs=repo/"docs"; api=docs/"api"; api.mkdir(parents=True,exist_ok=True); modules=[parse(p) for p in sorted(repo.glob(pattern))]; links=[]; total=0
    for mod,items in modules:
        blocks=sum(x[0]=="Block" for x in items); total+=blocks; description=DESC.get(mod,f"Declarations provided by the {mod} target module.")
        cards=[]
        for item in items:
            kind,name,header,line,doc=item
            card=f'<section class="card"><h3>{escape(kind)} {escape(name)}</h3><pre>{escape(chr(10).join(header))}</pre>'
            if kind=="Block":
                shape,result=call_shape(mod,item)
                card+=f'<p><strong>Purpose:</strong> {escape(api_note(name))}</p>{details(kind,name,header,mod)}<h4>Invocation pattern</h4><p>Use this pattern in the module that owns the peripheral. Replace each parameter name with a variable or value of the listed type. For instance-style calls, the first argument is the receiver and is written before the dot.</p><pre>{escape(shape)}</pre>'
                if result: card+=f'<p><strong>Result:</strong> <code>{escape(result)}</code>. Check this result before continuing; error variants and status values are part of the API contract.</p>'
            if doc: card+=f'<p>{escape(doc)}</p>'
            card+=f'<p class="muted">Source: {escape(mod)}.loom:{line}</p></section>'
            cards.append(card)
        body=f'<section class="hero"><p>{escape(description)}</p><p>This page documents each declaration from the checked-in SDK, with typed parameters, a readable purpose, an invocation pattern, and the source line. The patterns show argument positions; replace the names with real values in your application. <code>This</code> denotes the receiver for instance-style operations.</p><p>For hardware calls: initialize before use, inspect status/error results, keep buffers alive until transfers finish, and follow the board pin map and electrical limits.</p></section>'+flow_html(mod)+"".join(cards)
        (api/f"{mod}.html").write_text(shell(f"{title}: {mod} API",description,body,"../index.html","../tutorials.html","../api.html"),encoding="utf-8")
        links.append(f'<a class="card" href="api/{escape(mod)}.html"><h3>{escape(mod)}</h3><p>{escape(description)}</p><p class="muted">{blocks} blocks · {len(items)-blocks} type declarations</p></a>')
    overview=f'<section class="hero"><h2>Source-derived API catalog</h2><p>{len(modules)} modules and {total} callable blocks are indexed from this repository. Module pages contain every block signature and record or enum declaration. Confirm pin routing, clock, error, and electrical assumptions for your board.</p></section><div class="grid">'+"".join(links)+"</div>"
    (docs/"api.html").write_text(shell(f"{title} API Reference","Complete module signatures from the checked-in SDK.",overview),encoding="utf-8")
    welcome=f'''<section class="hero"><h2>Start here</h2><p>These documents cover setup, the Loom project shape, a first GPIO program, peripheral workflows, and the target SDK. Read the tutorial first; then use the API catalog to check exact names, parameter types, results, and implementation source locations.</p><p><a href="tutorials.html">Open the beginner course</a> · <a href="api.html">Browse all {total} callable blocks</a></p></section><div class="grid"><a class="card" href="tutorials.html"><h2>Beginner course</h2><p>Go from a configured board to GPIO, input, UART, buses, analog I/O, and target-specific features.</p></a><a class="card" href="api.html"><h2>API reference</h2><p>{len(modules)} source-indexed modules; every callable and declared type has its own entry.</p></a></div><section class="card"><h2>How to use the API pages</h2><ol><li>Find the hardware area, such as <code>Gpio</code>, <code>Uart</code>, or <code>I2c</code>.</li><li>Read the purpose and parameter table. A <code>This</code> parameter is the object before the dot in an instance call.</li><li>Follow the invocation pattern, replacing placeholders with values of the shown types.</li><li>Check the result or error before continuing. Keep DMA buffers valid until completion.</li><li>Open the source location to confirm target-specific details that depend on hardware revision or configuration.</li></ol></section><section class="card"><h2>Hardware is part of the program</h2><p>API availability and pin mappings do not guarantee that a peripheral is wired on your board. Verify the exact MCU and board revision, pin mux, voltage limits, clocking, and bus timing in the board schematic and chip reference manual.</p></section>'''
    index_path=docs/"index.html"
    index_path.write_text(shell(f"{title} Documentation","Beginner course, target setup, and complete source-indexed API reference.",welcome),encoding="utf-8")
    (docs/"tutorials.html").write_text(shell(f"Learn {title}","A practical beginner path for Loom on this target.",tutorial),encoding="utf-8")
    print(f"{title}: {len(modules)} modules; {total} callable blocks")
def main():
    docs=ROOT/"Loom"/"docs"; api=docs/"api"; api.mkdir(parents=True,exist_ok=True); modules=[parse(p) for p in sorted((ROOT/"Loom"/"stdlib").glob("*.loom"))]; links=[]; total=0
    for mod,items in modules:
        blocks=sum(x[0]=="Block" for x in items); total+=blocks; desc=DESC.get(mod,f"Standard-library declarations for {mod}."); cards=[]
        for item in items:
            kind,name,header,line,doc=item
            card=f'<section class="card"><h3>{escape(kind)} {escape(name)}</h3><pre>{escape(chr(10).join(header))}</pre>'
            if kind=="Block":
                shape,result=call_shape(mod,item)
                card+=f'<p><strong>Purpose:</strong> {escape(api_note(name))}</p>{details(kind,name,header,mod)}<h4>Invocation pattern</h4><p>Replace each parameter name with a value of the declared type. For instance-style calls, the first argument is the receiver and is written before the dot.</p><pre>{escape(shape)}</pre>'
                if result: card+=f'<p><strong>Result:</strong> <code>{escape(result)}</code>. Check this result before continuing; error variants and status values are part of the API contract.</p>'
            if doc: card+=f'<p>{escape(doc)}</p>'
            card+=f'<p class="muted">Source: {escape(mod)}.loom:{line}</p></section>'
            cards.append(card)
        body=f'<section class="hero"><p>{escape(desc)}</p><p>Signatures are read from <code>stdlib/{escape(mod)}.loom</code>. Each callable entry includes a purpose, typed parameters, invocation pattern, return type, and source location. Replace pattern names with application values. Review error results and ownership requirements before calling an API.</p></section>'+"".join(cards)
        if mod=="Net":
            body+='<section class="hero"><h2>Compiler-provided socket calls</h2><p>These low-level hosted networking calls are recognized by the compiler and therefore do not appear as ordinary Block declarations in <code>Net.loom</code>. Socket handles are signed integers; check failed opens for values below zero. TCP and UDP send operations may return short byte counts.</p></section>'
            builtins=[("Tcp_Listen","host : String, port : integer","Signed_32"),("Tcp_Listen_V6","host : String, port : integer","Signed_32"),("Tcp_Accept","listener_fd : Signed_32","Signed_32"),("Tcp_Connect","host : String, port : integer","Signed_32"),("Tcp_Connect_V6","host : String, port : integer","Signed_32"),("Tcp_Send","fd : Signed_32, data : Text or String","Signed_64"),("Tcp_Send_At","fd : Signed_32, data : Text, one_based_offset : integer","Signed_64"),("Tcp_Send_Slice","fd : Signed_32, bytes : Unsigned_8 Slice","Signed_64"),("Tcp_Receive","fd : Signed_32, max_bytes : integer","Text"),("Tcp_Receive_Buffer","fd : Signed_32, buffer : Unsigned_8 Pointer, capacity : integer","Signed_64"),("Tcp_Close","fd : Signed_32","Signed_32"),("Udp_Bind","host : String, port : integer","Signed_32"),("Udp_Bind_V6","host : String, port : integer","Signed_32"),("Udp_Connect","host : String, port : integer","Signed_32"),("Udp_Connect_V6","host : String, port : integer","Signed_32"),("Udp_Send","fd : Signed_32, data : Text or String","Signed_64"),("Udp_Send_Slice","fd : Signed_32, bytes : Unsigned_8 Slice","Signed_64"),("Udp_Send_To","fd : Signed_32, host : String, port : integer, data : Text","Signed_64"),("Udp_Send_To_V6","fd : Signed_32, host : String, port : integer, data : Text","Signed_64"),("Udp_Send_To_Slice","fd : Signed_32, host : String, port : integer, bytes : Unsigned_8 Slice","Signed_64"),("Udp_Send_To_Slice_V6","fd : Signed_32, host : String, port : integer, bytes : Unsigned_8 Slice","Signed_64"),("Udp_Receive_From","fd : Signed_32, max_bytes : integer","Text"),("Udp_Receive_Buffer","fd : Signed_32, buffer : Unsigned_8 Pointer, capacity : integer","Signed_64"),("Udp_Close","fd : Signed_32","Signed_32"),("Socket_Set_Timeout","fd : Signed_32, timeout_ms : integer","Signed_32"),("Socket_Wait","fd : Signed_32, event_mask : Unsigned_32, timeout_ms : integer","Signed_32"),("Socket_Set_Nonblocking","fd : Signed_32, enabled : Boolean","Signed_32"),("Socket_Get_Error","fd : Signed_32","Signed_32"),("System_Random","buffer : Unsigned_8 Pointer, capacity : integer","Signed_64"),("Tls_Client_New","host : String, ca_path : String","Signed_64"),("Tls_Connect","handle : Signed_64, fd : Signed_32","Signed_32"),("Tls_Send","handle : Signed_64, data : Text or String","Signed_64"),("Tls_Send_Slice","handle : Signed_64, bytes : Unsigned_8 Slice","Signed_64"),("Tls_Receive","handle : Signed_64, max_bytes : integer","Text"),("Tls_Receive_Buffer","handle : Signed_64, buffer : Unsigned_8 Pointer, capacity : integer","Signed_64"),("Tls_Close","handle : Signed_64","Signed_32"),("Tls_Set_Alpn","handle : Signed_64, protocols : Text","Signed_32"),("Tls_Get_Alpn","handle : Signed_64","Text"),("Quic_Initial_Keys","dcid_hex : Text","Text"),("Quic_Hp_Mask","hp_hex : Text, sample_hex : Text","Text"),("Quic_Encrypt","key_hex : Text, iv_hex : Text, packet_number : integer, associated_data_hex : Text, plaintext_hex : Text","Text"),("Quic_Decrypt","key_hex : Text, iv_hex : Text, packet_number : integer, associated_data_hex : Text, ciphertext_hex : Text","Text")]
            body+=''.join(f'<section class="card"><h3>{escape(name)}</h3><pre>{escape(name+"("+params+") Produces "+result)}</pre><p>Call shape:</p><pre>Result = {escape(name)}({escape(parameter_names(params))})</pre><p>Check the return value. Byte counts can be shorter than the requested payload; receive operations can return empty data on timeout or close.</p></section>' for name,params,result in builtins)
        (api/f"{mod}.html").write_text(shell(f"Loom standard library: {mod}",desc,body,"../index.html","../learn.html","../api.html"),encoding="utf-8"); links.append(f'<a class="card" href="api/{escape(mod)}.html"><h3>{escape(mod)}</h3><p>{blocks} callable blocks · {len(items)-blocks} type declarations</p></a>')
    body=f'<section class="hero"><h2>Learn in order</h2><ol><li><a href="start.html">Install Loom and create a project.</a></li><li><a href="learn.html">Work through the language lessons.</a></li><li>Use this catalog for exact standard-library signatures.</li><li>Continue with <a href="lasm.html">Loom-LASM</a> or a target guide.</li></ol><p>{len(modules)} modules and {total} callable blocks indexed.</p></section><div class="grid">'+"".join(links)+"</div>"
    (docs/"api.html").write_text(shell("Loom Standard Library API","Source-derived standard-library reference.",body,"index.html","learn.html","api.html"),encoding="utf-8")
    print(f"Loom: {len(modules)} standard modules; {total} callable blocks")
    def lessons(board, module, pin_expr, button_expr, pin_type, button_init, pin_note, bus_note, extra):
        return f'''<section class="hero"><h2>Before you start</h2><p>This walkthrough assumes the Loom compiler and this board's toolchain are installed. From the repository root, install this repository's toolchain with <code>./scripts/install_toolchain.sh</code>, then check registration with <code>loom toolchains</code>. Connect the board using the correct USB/UART adapter and keep the board's pinout open while wiring.</p><p><strong>Board:</strong> {board}. {pin_note} Confirm the MCU variant and board revision before copying pin numbers or electrical limits.</p></section>
<section class="card"><h2>1. Understand a Loom firmware project</h2><p>A project has a <code>config.toml</code> file and a source file named by <code>[build].main</code>. The toolchain entry selects the board runtime, linker setup, and target. The app's source owns application behavior; BSP modules expose hardware operations.</p><pre>[project]
name = "First_Board"
version = "1.0.0"

[build]
main = "src/main.loom"
sources = ["src/*.loom"]
target-dir = "target"
executable = "First_Board"
target = "{ 'thumbv6m-none-eabi' if 'Pico' in board else ('xtensa-esp32-elf' if 'ESP32' in board else 'thumbv7em-none-eabihf') }"
cpu = "{ 'cortex-m0plus' if 'Pico' in board else ('esp32' if 'ESP32' in board else 'cortex-m4') }"
baremetal = true

[toolchain]
name = "{ 'rp2040' if 'Pico' in board else ('esp32' if 'ESP32' in board else 'stm32f411') }"</pre><p>Use the exact values matching your board and installed toolchain. For ESP32-C3, select the RISC-V target/toolchain configuration rather than the classic ESP32 Xtensa settings.</p></section>
<section class="card"><h2>2. Build your first heartbeat</h2><p>Create <code>src/main.loom</code>. The example configures one output, then toggles it every half second.</p><pre>Module Main

Block Main
Declares
    Led : {pin_type} = {pin_expr}
Implements
    Led.Init_Output()
    Loop
        Led.Toggle()
        Time.Sleep_MS(500)
    End Loop
End Main</pre><p>{pin_note} <code>Init_Output</code> must happen before writes or toggles. A loop delay controls the blink period: 500 ms on and 500 ms off gives about one full cycle per second.</p><p>Build from the project directory with <code>loom check</code> followed by <code>loom build</code>. Resolve diagnostics first; then flash using the board's documented programmer or bootloader workflow. Loom-Pico supports <code>loom flash</code> and <code>loom monitor</code>; other boards may need an external flash utility.</p></section>
<section class="card"><h2>3. Add readable diagnostics</h2><p>For a first hardware project, keep a log path available. RP2040's Loom-Pico runtime sends <code>Print</code> through USB CDC after the host opens the serial port. STM32's example uses the configured USB CDC runtime. ESP32 board/runtime output depends on the selected target and serial configuration.</p><pre>Print("Application started\\n")
Loop
    Led.Toggle()
    Print("heartbeat\\n")
    Time.Sleep_MS(500)
End Loop</pre><p>Use logs to distinguish a firmware that failed to start from one that started but is using the wrong pin or peripheral configuration. Avoid logging from timing-critical sections.</p></section>
<section class="card"><h2>4. Read a button safely</h2><p>Pick a free pin from your board schematic. Configure it as an input and select a pull-up or pull-down that matches your wiring. This complete entry-point example assumes an active-low button between the pin and ground with an internal pull-up enabled.</p><pre>Module Main

Block Main
Declares
    Button : {pin_type} = {button_expr}
Implements
    {button_init}
    Loop
        If not Button.Read()
            Print("button pressed\\n")
        End If
        Time.Sleep_MS(10)
    End Loop
End Main</pre><p>Check the exact enum and return type in the {module} API page; target variants can differ. Debounce mechanical switches in software and avoid assuming an input is stable on a single sample.</p></section>
<section class="card"><h2>5. Work with serial and buses</h2><p>Start with UART for logs and point-to-point devices. Then add I²C or SPI only after checking voltage levels, pin mux, bus pull-ups, chip select, and device timing.</p><ul><li><strong>UART:</strong> select TX/RX pins, call <code>From_Pins</code> or the target constructor, initialize baud rate, then use byte/string calls. Match baud, parity, and framing on both ends.</li><li><strong>I²C:</strong> initialize SDA/SCL and bus frequency; use the device's 7-bit address and check each status. I²C typically needs external pull-up resistors.</li><li><strong>SPI:</strong> initialize SCLK/MOSI/MISO and chip select; match mode and frequency to the peripheral datasheet. Keep chip select asserted for the full transaction.</li></ul><p>{bus_note}</p></section>
<section class="card"><h2>6. Analog, PWM, and transfers</h2><ul><li><strong>ADC:</strong> initialize the ADC and selected analog pin, read raw counts, then scale using the board's reference voltage and calibration. Never apply a voltage above the MCU pin limit.</li><li><strong>PWM:</strong> choose an allowed pin/channel, configure wrap and clock divider or frequency, then set duty. Verify whether the API expects a fraction, percent, or raw compare value.</li><li><strong>DMA:</strong> keep source and destination buffers valid and correctly sized until completion. Do not reuse a buffer until the transfer is complete or aborted.</li></ul><p>The exact modules and signatures are listed in the <a href="api.html">API reference</a>. API documentation cannot replace the chip reference manual for register timing or electrical constraints.</p></section>
<section class="card"><h2>7. Target-specific capabilities</h2>{extra}<p>Optional modules are target-specific. A call that exists for one BSP may not exist on another; inspect the module catalog before sharing source across boards.</p></section>
<section class="card"><h2>8. Debugging checklist</h2><ol><li>Read the full compiler diagnostic and fix the first error before later cascades.</li><li>Confirm <code>config.toml</code> target, CPU, toolchain name, entry source, and linker/runtime selection.</li><li>Check board power, reset, boot mode, programmer wiring, and selected serial port.</li><li>Verify the LED or peripheral pin from the exact board schematic; module constants do not prove all revisions route the same pin.</li><li>For a bus, inspect voltage, common ground, pin mux, pull-ups, address/mode, and signal traces.</li><li>Use the module page's source link to inspect implementation-specific limits and return values.</li></ol></section>'''
    pico=lessons("Raspberry Pi Pico / RP2040", "Gpio", "Gpio.PICO_LED_PIN", "Gpio.Pin_15", "Gpio.Pin", "Button.Init_Input(Gpio.Pull.Up)", "The original Raspberry Pi Pico routes its onboard LED to GPIO 25. Some RP2040 boards use a different pin or an LED driven through a separate chip.", "RP2040 exposes two UART, two SPI, and two I²C controllers, plus ADC, PWM, PIO, DMA, RTC, and dual-core support.", '<ul><li><strong>PIO:</strong> load an instruction program and configure a state machine before enabling it.</li><li><strong>Multicore:</strong> define ownership and synchronization for shared data before launching core 1.</li><li><strong>USB CDC:</strong> wait for configuration before relying on the host serial connection.</li></ul>').replace("Gpio.Set_Pulls(Gpio.Pull.Up)","Gpio.Set_Pulls(Gpio.Pull.Up)")
    esp=lessons("ESP32 family", "GPIO", "GPIO.LED_PIN", "GPIO.From_Pin(18)", "GPIO.Pin", "_ = Button.Configure_Input(GPIO.Pull.Up)", "The BSP's example LED constant is GPIO 2. ESP32 module variants differ: check module documentation, flash wiring, strapping pins, and the board schematic before driving a pin.", "Classic ESP32 and ESP32-C3 use different CPU architectures. Confirm the target in project configuration; not every peripheral is available on every chip.", '<ul><li><strong>Wi-Fi:</strong> initialize the radio, select station or access-point mode, then start/connect and check each status. Store credentials outside public source control.</li><li><strong>BLE:</strong> initialize, configure advertising or GATT, and handle connection and receive events.</li><li><strong>NVS / OTA:</strong> check storage and image-update status. Validate firmware authenticity and rollback behavior in the product design.</li><li><strong>RMT, I²S, TWAI, touch:</strong> these specialized peripherals need chip-specific pin and timing validation.</li></ul>').replace("Gpio.Pull.Up", "GPIO.Pull.Up")
    stm=lessons("STM32F411CEU6", "Gpio", "Gpio.LED_PIN", "Gpio.PA0", "Gpio.Pin", "Button.Init_Input(Gpio.Pull.Up)", "The checked-in BSP maps LED_PIN to PC13 for its Black Pill example. Many boards use active-low LEDs; verify board revision and polarity.", "STM32F411 provides alternate-function routing, multiple SPI/I²C/UART peripherals, ADC, timers/PWM, DMA, RTC, and USB device support according to pin mapping.", '<ul><li><strong>Alternate functions:</strong> select the exact AF number supported by that pin and peripheral in the datasheet.</li><li><strong>Clock tree:</strong> establish a known clock configuration before depending on baud rates, timer frequencies, or USB.</li><li><strong>Watchdog:</strong> feed only after meaningful progress; do not hide deadlocks by feeding unconditionally in a timer interrupt.</li><li><strong>USB CDC:</strong> USB needs correct clocking, descriptors/runtime setup, and a host connection before data is available.</li></ul>')
    make_site(ROOT/"Loom-Pico","Loom-Pico · RP2040","sdk/targets/rp2040/bsp/*.loom",pico)
    make_site(ROOT/"Loom-ESP","Loom-ESP · ESP32","sdk/targets/esp32/bsp/*.loom",esp)
    make_site(ROOT/"Loom-STM32","Loom-STM32 · STM32F411","sdk/targets/stm32f411/bsp/*.loom",stm)
if __name__=="__main__": main()
