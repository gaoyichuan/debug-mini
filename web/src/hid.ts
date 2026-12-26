// Debug Mini uses unnumbered 64-byte Feature and Input reports on interface 8.
export const filter = { vendorId: 0x1209, productId: 1, usagePage: 0xff31, usage: 1 }
export const romFilter = { vendorId: 0x34b7, productId: 5, usagePage: 0xff00, usage: 1 }
export const product = 'Debug Mini'
export const modes = ['ADJ', '5V', '3V3', '无效']
export const fixed = [0, 5000, 3300, 0]
export const faultNames = ['正常', '过流告警', '过压', '监测异常', '定时器异常', '过流', '欠压']
export const canStates = ['运行中', '警告', '错误被动', '总线关闭', '已停止', '重新入网']
export const sleep = (ms: number) => new Promise<void>((resolve) => setTimeout(resolve, ms))
export const serialRE = /^[0-9a-f]{32}$/
const encoder = new TextEncoder()
const decoder = new TextDecoder()

export function check(ok: unknown, message: string): asserts ok {
  if (!ok) throw new Error(message)
}

function text(view: DataView, start: number, size: number) {
  return decoder.decode(new Uint8Array(view.buffer, view.byteOffset + start, size)).replace(/\0+$/, '')
}

export function payload(view: DataView) {
  if (view.byteLength === 65 && view.getUint8(0) === 0) {
    return new DataView(view.buffer, view.byteOffset + 1, 64)
  }
  check(view.byteLength === 64, '设备返回的 HID 报文长度不正确')
  return view
}

export function status(report: DataView) {
  const d = payload(report)
  const u32 = (offset: number) => d.getUint32(offset, true)
  check(text(d, 0, 4) === 'DM01', '未收到 Debug Mini 状态帧')
  const flags = u32(8)
  const fault = (flags >>> 16) & 15
  const bit = (n: number) => !!(flags & (1 << n))
  const mv = u32(20),
    ua = d.getInt32(24, true)
  return {
    uptime: u32(4),
    vtref: u32(12),
    vref: u32(16),
    mv,
    ua,
    mw: (mv * ua) / 1e6,
    cpu: u32(28),
    mcan: u32(32),
    can: u32(36),
    canFault: u32(40),
    tx: u32(44),
    rx: u32(48),
    adc: bit(0),
    ina: bit(1),
    dapRef: bit(2),
    ioRef: bit(3),
    dap: bit(4),
    en: bit(5),
    alert: bit(6),
    mode: (flags >>> 8) & 3,
    armed: bit(10),
    timer: bit(11),
    currentWarning: bit(12),
    continuous: bit(13),
    pending: bit(14),
    ramp: bit(15),
    fault,
    resetRequired: fault === 2 || fault === 4,
    target: u32(60) >>> 19,
  }
}
export type Reading = ReturnType<typeof status>
export interface Info {
  version: string
  serial: string
}

export function matches(d: HIDDevice, f = filter) {
  return (
    d.vendorId === f.vendorId &&
    d.productId === f.productId &&
    d.collections.some((c) => c.usagePage === f.usagePage && c.usage === f.usage)
  )
}
export async function choose(f = filter) {
  const picked = await navigator.hid.requestDevice({ filters: [f] })
  if (!picked.length) return
  check(picked.length === 1 && matches(picked[0], f), '请只选择一台设备')
  return picked[0]
}

function feature(name: string) {
  const bytes = new Uint8Array(64)
  bytes.set(encoder.encode(name))
  return bytes
}

export async function readInfo(d: HIDDevice): Promise<Info | null> {
  // Prior firmware stalls this request. Keep telemetry and manual BOOT available.
  try {
    await d.sendFeatureReport(0, feature('INFO'))
  } catch {
    await snapshot(d)
    return null
  }
  const view = payload(await d.receiveFeatureReport(0))
  if (text(view, 0, 4) === 'DM01') return null
  const serial = text(view, 32, 32)
  check(
    text(view, 0, 4) === 'INFO' && text(view, 4, 12) === product && serialRE.test(serial),
    'INFO 响应无效，请重新连接',
  )
  return { version: text(view, 16, 16), serial }
}

export async function snapshot(d: HIDDevice) {
  let view = payload(await d.receiveFeatureReport(0))
  if (text(view, 0, 4) === 'INFO') view = await d.receiveFeatureReport(0)
  return status(view)
}

async function sendPower(d: HIDDevice, command: 'VOUT' | 'VON1', mv: number, arg: number) {
  const packet = feature(command)
  const v = new DataView(packet.buffer)
  v.setUint32(4, mv, true)
  v.setUint32(8, arg, true)
  await d.sendFeatureReport(0, packet)
}

export async function off(d: HIDDevice) {
  await sendPower(d, 'VOUT', 0, 0)
  const st = await snapshot(d)
  check(!st.en && !st.armed && !st.pending, '尚未确认输出关断，请检查设备')
  return st
}

export async function enable(d: HIDDevice, mode: number, mv: number) {
  const st = await snapshot(d)
  check(st.mode === mode && mode < 3 && (!mode || fixed[mode] === mv), '请核对 SW2 实体档位')
  check(Number.isInteger(mv) && mv >= 1800 && mv <= 5000, '电压范围为 1.800–5.000 V')
  check(st.ina && st.timer && !st.resetRequired && !st.alert, '请检查电源监测和故障状态')
  check(st.armed || st.mv <= 150, '请等待 VOUT 降至 150 mV 以内')
  try {
    await sendPower(d, 'VON1', mv, mode)
    const start = performance.now()
    while (performance.now() - start < 1500) {
      const next = await snapshot(d)
      check(
        !next.fault &&
          next.ina &&
          !next.alert &&
          next.mode === mode &&
          next.target === mv &&
          (next.pending || (next.armed && next.continuous)),
        '请核对电源状态和 SW2 档位',
      )
      if (next.pending && next.mv > 150) return next
      if (next.en && !next.ramp && Math.abs(next.mv - mv) <= 120) return next
      await sleep(25)
    }
    throw new Error('输出稳定超时')
  } catch (e) {
    try {
      await off(d)
    } catch {
      throw new Error('命令失败，未确认输出关断，请检查设备')
    }
    throw e
  }
}

export async function enterRom(d: HIDDevice, serial: string) {
  check(serialRE.test(serial), '请先获取设备序列号')
  let st = await snapshot(d)
  if (st.uptime < 500) {
    await sleep(500 - st.uptime)
    st = await snapshot(d)
  }
  check(st.can === 4 && !st.dap, '请停止 CAN 和调试后重试')
  const packet = feature('DMUPISP1')
  packet.set(encoder.encode(serial), 8)
  new DataView(packet.buffer).setUint32(40, st.uptime, true)
  try {
    await d.sendFeatureReport(0, packet)
  } catch {
    throw new Error('设备未进入升级模式，请关闭串口、CAN 和调试客户端后重试')
  }
}
