import { UiError, type Message, type MessageKey } from './i18n'

// Debug Mini uses unnumbered 64-byte Feature and Input reports on interface 8.
export const filter = { vendorId: 0x1209, productId: 1, usagePage: 0xff31, usage: 1 }
export const romFilter = { vendorId: 0x34b7, productId: 5, usagePage: 0xff00, usage: 1 }
export const product = 'Debug Mini'
export const modes = ['ADJ', '5V', '3V3']
export const fixed = [0, 5000, 3300, 0]
export const faultNames: MessageKey[] = [
  'normal',
  'alert',
  'overvoltage',
  'monitorFault',
  'timerFault',
  'overcurrent',
  'undervoltage',
]
export const canStates: MessageKey[] = [
  'canActive',
  'canWarning',
  'canPassive',
  'canOff',
  'canStopped',
  'canRejoining',
]
export const sleep = (ms: number) => new Promise<void>((resolve) => setTimeout(resolve, ms))
export const serialRE = /^[0-9a-f]{32}$/
const encoder = new TextEncoder()
const decoder = new TextDecoder()

export function check(ok: unknown, message: Message): asserts ok {
  if (!ok) throw new UiError(message)
}

function text(view: DataView, start: number, size: number) {
  return decoder.decode(new Uint8Array(view.buffer, view.byteOffset + start, size)).replace(/\0+$/, '')
}

export function payload(view: DataView) {
  if (view.byteLength === 65 && view.getUint8(0) === 0) {
    return new DataView(view.buffer, view.byteOffset + 1, 64)
  }
  check(view.byteLength === 64, 'hidLength')
  return view
}

export function status(report: DataView) {
  const d = payload(report)
  const u32 = (offset: number) => d.getUint32(offset, true)
  check(text(d, 0, 4) === 'DM01', 'noStatus')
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
  check(picked.length === 1 && matches(picked[0], f), 'singleDevice')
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
    'invalidInfo',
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
  check(!st.en && !st.armed && !st.pending, 'offUnconfirmed')
  return st
}

export async function enable(d: HIDDevice, mode: number, mv: number) {
  const st = await snapshot(d)
  check(st.mode === mode && mode < 3 && (!mode || fixed[mode] === mv), 'checkMode')
  check(Number.isInteger(mv) && mv >= 1800 && mv <= 5000, 'invalidVoltage')
  check(st.ina && st.timer && !st.resetRequired && !st.alert, 'checkSupply')
  check(st.armed || st.mv <= 150, 'discharge')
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
        'checkPowerMode',
      )
      if (next.pending && next.mv > 150) return next
      if (next.en && !next.ramp && Math.abs(next.mv - mv) <= 120) return next
      await sleep(25)
    }
    throw new UiError('timeout')
  } catch (e) {
    try {
      await off(d)
    } catch {
      throw new UiError('failedOff')
    }
    throw e
  }
}

export async function enterRom(d: HIDDevice, serial: string) {
  check(serialRE.test(serial), 'needSerial')
  let st = await snapshot(d)
  if (st.uptime < 500) {
    await sleep(500 - st.uptime)
    st = await snapshot(d)
  }
  check(st.can === 4 && !st.dap, 'stopCan')
  const packet = feature('DMUPISP1')
  packet.set(encoder.encode(serial), 8)
  new DataView(packet.buffer).setUint32(40, st.uptime, true)
  try {
    await d.sendFeatureReport(0, packet)
  } catch {
    throw new UiError('noRom')
  }
}
