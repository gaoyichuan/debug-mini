import type { MessageKey } from './i18n'
// Rev2651. Each pair is one column on the front header, odd contact first.
// Keep the physical pin number independent of the viewing side and protocol.
type Direction =
  'input' | 'output' | 'bidirectional' | 'openDrain' | 'commonGround' | 'differential' | 'reserved'
type Kind = 'ref' | 'power' | 'gnd' | 'dap' | 'uart' | 'aux' | 'can' | 'rs485' | 'spare'
type Target = string | { key: MessageKey }
type Signal = {
  net: string
  mark: string
  name: string
  kind: Kind
  direction: Direction
  target: Target
  note: MessageKey
}
function signal(
  net: string,
  mark: string,
  name: string,
  kind: Kind,
  direction: Direction,
  target: Target,
  note: MessageKey,
): Signal {
  return { net, mark, name, kind, direction, target, note }
}

const ground = signal('GND', 'GND', 'GND', 'gnd', 'commonGround', 'GND', 'gndNote')
const vout = signal('VOUT', 'OUT', 'VOUT', 'power', 'output', { key: 'powerIn' }, 'voutNote')
const io = signal('VREF_IO', 'VIO', 'VREF', 'ref', 'input', { key: 'ioPower' }, 'ioNote')
const headers = [
  {
    id: 'J2',
    title: 'SWD / JTAG',
    pins: [
      signal('VTREF_DAP', 'VTR', 'VTref', 'ref', 'input', { key: 'debugPower' }, 'vtrefNote'),
      signal('TGT_SWDIO_TMS', 'DIO', 'SWDIO', 'dap', 'bidirectional', 'SWDIO', 'swdioNote'),
      ground,
      signal('TGT_SWCLK_TCK', 'CLK', 'SWCLK', 'dap', 'output', 'SWCLK', 'swclkNote'),
      ground,
      signal('TGT_SWO_TDO', 'SWO', 'TDO', 'dap', 'input', 'TDO', 'tdoNote'),
      signal('TGT_NTRST', 'TRS', 'nTRST', 'dap', 'openDrain', 'nTRST', 'trstNote'),
      signal('TGT_TDI', 'TDI', 'TDI', 'dap', 'output', 'TDI', 'tdiNote'),
      ground,
      signal('TGT_NRESET', 'RST', 'nRESET', 'dap', 'openDrain', 'nRESET', 'resetNote'),
    ],
  },
  {
    id: 'J3',
    title: 'UART / AUX',
    pins: [
      vout,
      vout,
      io,
      ground,
      signal('TGT_UART1_TX', 'TXD', 'TXD', 'uart', 'output', 'RXD', 'txNote'),
      signal('TGT_AUX_CH0', 'AX0', 'AUX TX', 'aux', 'output', 'RXD', 'auxTxNote'),
      signal('TGT_UART1_RX', 'RXD', 'RXD', 'uart', 'input', 'TXD', 'rxNote'),
      signal('TGT_AUX_CH1', 'AX1', 'AUX RX', 'aux', 'input', 'TXD', 'auxRxNote'),
      signal('TGT_UART1_RTS', 'RTS', 'RTS', 'uart', 'output', 'CTS', 'rtsNote'),
      signal('TGT_AUX_CH2', 'AX2', 'AUX2', 'spare', 'reserved', { key: 'leaveOpen' }, 'aux2Note'),
      signal('TGT_UART1_DTR', 'DTR', 'DTR', 'uart', 'output', { key: 'dsr' }, 'dtrNote'),
      signal('TGT_AUX_CH3', 'AX3', 'AUX3', 'spare', 'reserved', { key: 'leaveOpen' }, 'aux3Note'),
      ground,
      ground,
    ],
  },
  {
    id: 'J4',
    title: 'CAN / RS485',
    pins: [
      signal('CAN_H', 'CNH', 'CAN H', 'can', 'differential', 'CAN_H', 'canHNote'),
      signal('CAN_L', 'CNL', 'CAN L', 'can', 'differential', 'CAN_L', 'canLNote'),
      ground,
      ground,
      signal('RS485_A', 'RSA', 'A (+)', 'rs485', 'differential', 'A (+)', 'rsANote'),
      signal('RS485_B', 'RSB', 'B (−)', 'rs485', 'differential', 'B (−)', 'rsBNote'),
    ],
  },
]
export const groups = headers.map((group) => ({
  ...group,
  pins: group.pins.map((p, i) => ({ ...p, port: group.id, num: i + 1, id: group.id + '-' + (i + 1) })),
}))
export type Pin = (typeof groups)[number]['pins'][number]
export const pins = groups.flatMap((g) => g.pins)

// Recommended wiring. Other common grounds remain available on the diagram.
function guide(label: string, header: string, main: number[], optional: number[], tip: MessageKey) {
  const at = (num: number) => pins.find((p) => p.id === header + '-' + num)!
  return { label, main: main.map(at), optional: optional.map(at), tip }
}
export const guides = [
  guide('SWD', 'J2', [2, 4, 1, 3], [10], 'swdTip'),
  guide('JTAG', 'J2', [2, 4, 6, 8, 1, 3], [7, 10], 'jtagTip'),
  guide('UART', 'J3', [5, 7, 3, 4], [9, 11], 'uartTip'),
  guide('AUX', 'J3', [6, 8, 3, 4], [], 'auxTip'),
  guide('CAN-FD', 'J4', [1, 2, 3], [], 'canTip'),
  guide('RS485', 'J4', [5, 6, 4], [], 'rsTip'),
  guide('supply', 'J3', [2, 4], [1, 3], 'supplyTip'),
]
export type Guide = (typeof guides)[number]
export function includesPin(g: Guide, p: Pin) {
  return g.main.includes(p) || g.optional.includes(p)
}
export function defaultGuide(p: Pin) {
  if (p.kind === 'spare') return guides.find((g) => g.label === 'AUX')!
  return (
    guides.find((g) => g.main.includes(p)) ??
    guides.find((g) => g.optional.includes(p)) ??
    guides.find((g) => g.main[0].port === p.port)!
  )
}
export function describe(pin: Pin, mode: string): Pin {
  if (mode === 'JTAG') {
    if (pin.num === 2 && pin.port === 'J2')
      return {
        ...pin,
        name: 'TMS',
        direction: 'output',
        target: 'TMS',
        note: 'tmsNote',
      }
    if (pin.num === 4 && pin.port === 'J2') return { ...pin, name: 'TCK', target: 'TCK', note: 'tckNote' }
  }
  if (mode === 'supply' && pin.id === 'J3-1') return { ...pin, target: { key: 'jumper3' } }
  if (mode === 'supply' && pin.id === 'J3-3')
    return {
      ...pin,
      target: { key: 'jumper1' },
      note: 'jumperNote',
    }
  return pin
}
